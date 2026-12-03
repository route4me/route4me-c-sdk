from pathlib import Path
import collections
import re
import subprocess

def output(*args, cwd=None):
    return subprocess.check_output(args, text=True, cwd=cwd)

def public_symbols(archive):
    rows = output("nm", "-g", "--defined-only", "-P", archive).splitlines()
    symbols = {tuple(row.split()[:2]) for row in rows if len(row.split()) >= 2}
    if ("get_route_by_id", "T") not in symbols or ("deserialize", "T") not in symbols:
        raise ValueError("unexpected archive symbol listing")
    return symbols

def archive_sizes(archive):
    members = output("ar", "t", archive).splitlines()
    return {member:len(subprocess.check_output(["ar","p",archive,member])) for member in members}

def elf_layout(binary):
    columns = re.compile(r"^\s*\[\s*\d+\]\s+(\S+)\s+\S+\s+([0-9a-fA-F]+)\s+[0-9a-fA-F]+\s+([0-9a-fA-F]+)\s+[0-9a-fA-F]+\s+([A-Za-z]+)\s+")
    layout = {}
    for row in output("readelf", "-WS", binary).splitlines():
        match = columns.match(row)
        if match:
            name, start, size, flags = match.groups()
            if "A" in flags and "W" not in flags:
                layout[name] = (int(start,16), int(size,16), "X" in flags)
    if ".text" not in layout:
        raise ValueError(f"missing executable text in {binary}")
    return layout

def sdk_attribution(map_path, sections):
    # Use only the final output mapping. GNU ld also lists discarded sections earlier.
    mapping = map_path.read_text().split("Linker script and memory map", 1)[1]
    contributions = collections.Counter()
    members = set()
    current = None
    for line in mapping.splitlines():
        if line and not line[0].isspace():
            current = line.split()[0] if line.startswith(".") else None
            continue
        if current not in sections or "libroute4me.a(" not in line:
            continue
        matched = re.match(r"^\s+(?:\.\S+\s+)?(0x[\da-fA-F]+)\s+(0x[\da-fA-F]+)\s+\S*libroute4me\.a\(([^)]+)\)\s*$", line)
        if not matched:
            raise ValueError(f"unexpected input section record: {line}")
        start, length, member = matched.groups()
        start, length = int(start, 16), int(length, 16)
        base, size, _ = sections[current]
        if length and not base <= start < start + length <= base + size:
            raise ValueError(f"out-of-bounds input section: {line}")
        members.add(member)
        contributions[current] += length
    if not members or any(contributions[k] > sections[k][1] for k in contributions):
        raise ValueError("inconsistent SDK member attribution")
    return contributions, members

def sizes(binary, map_path):
    sections = elf_layout(binary)
    attributed, members = sdk_attribution(map_path, sections)
    groups = {".text":[".text"], ".rodata":[".rodata"] if ".rodata" in sections else [], "alloc_rx":[s for s,t in sections.items() if t[2]], "alloc_ro":[s for s,t in sections.items() if not t[2]]}
    result = {}
    for label, names in groups.items():
        total = sum(sections[s][1] for s in names)
        sdk = sum(attributed[s] for s in names)
        result[label] = (total, sdk, total - sdk)
    needed = re.findall(r"\(NEEDED\).*\[([^\]]+)\]", output("readelf", "-dW", binary))
    return result, sorted(members), needed

import shlex
import statistics
import sys
import time

def run(*args, cwd=None):
    subprocess.run(args, cwd=cwd, check=True)

def timed(*args, cwd=None):
    start = time.monotonic_ns()
    run(*args, cwd=cwd)
    return (time.monotonic_ns() - start) / 1_000_000

def linker_command(build, app):
    command = output("ninja", "-C", build, "-t", "commands", app).splitlines()[-1]
    argv = shlex.split(command)
    if argv[:2] == [":", "&&"] and argv[-2:] == ["&&", ":"]:
        argv = argv[2:-2]
    if "gcc" not in Path(argv[0]).name or any(arg in ("&&", ";", "|") for arg in argv):
        raise ValueError(f"unexpected consumer link command: {command}")
    return argv

def measure(project, sdk, prefix, work):
    samples = 5
    objects = work / "objects"
    objects.mkdir()
    builds = [work / "ordinary", work / "sections"]
    includes = ["-I" + str(sdk / "include"), "-isystem", str(prefix / "include")]
    def compile_c(name, source, *flags):
        run("gcc", "-std=c11", "-O3", "-DNDEBUG", *includes, *flags, "-c", source, "-o", objects / (name + ".o"))
    compile_c("single", sdk / "examples/GetRouteById.c")
    for name, example in [("route_table", "RouteDataTable"), ("order", "GetOrder"), ("vehicles", "VehicleReads")]:
        compile_c(name, sdk / "examples" / (example + ".c"), "-Dmain=" + name)
    compile_c("dispatcher", project / "dispatcher.c")
    compile_c("deserialize", project / "deserialize.c")
    old_objects = {p:p.read_bytes() for p in objects.glob("*.o")}
    fixture = work / "example.json"
    fixture.write_bytes(b'{"id":1}\n')

    for build in builds:
        run("cmake", "-S", project, "-B", build, "-G", "Ninja", "-DCMAKE_C_COMPILER=gcc",
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_PREFIX_PATH=" + str(prefix),
            "-DSDK_SOURCE=" + str(sdk), "-DOBJECTS=" + str(objects), "-DBUILD_TESTING=OFF",
            "-DSPLIT_SECTIONS=" + ("ON" if build.name == "sections" else "OFF"))
        run("ninja", "-C", build, "-j2", "route4me")  # warm each build once
    build_times = {build:[] for build in builds}
    for trial in range(3):
        for build in builds[::1 if trial % 2 == 0 else -1]:
            run("ninja", "-C", build, "-t", "clean")
            build_times[build].append(timed("ninja", "-C", build, "-j2", "route4me"))
    apps = ["single-gc", "single-no-gc", "broad-gc", "broad-no-gc", "deserialize-gc", "deserialize-no-gc"]
    jobs = [(build, app, linker_command(build, app)) for app in apps for build in builds]
    link_times = {(build, app):[] for build, app, _ in jobs}
    for trial in range(samples + 1):
        for build, app, args in jobs[::1 if trial % 2 == 0 else -1]:
            elapsed = timed(*args, cwd=build)
            if trial:
                link_times[build, app].append(elapsed)
    archives = [build / "sdk/lib/libroute4me.a" for build in builds]
    old = public_symbols(archives[0])
    new = public_symbols(archives[1])
    if old != new:
        raise ValueError(f"global archive symbols differ: {sorted(old ^ new)}")
    for build, archive in zip(builds, archives):
        print("build", build.name, "median_ms", round(statistics.median(build_times[build]), 3),
              "samples", len(build_times[build]), "archive_bytes", archive.stat().st_size,
              "object_bytes", archive_sizes(archive), "global_names_types", len(old))
    for build, app, args in jobs:
        binary = build / app
        original = binary.read_bytes()
        map_file = binary.with_suffix(".map")
        run(*args, "-Wl,-Map," + str(map_file), cwd=build)
        if binary.read_bytes() != original:
            raise ValueError(f"diagnostic map changed {app}")
        byte_counts, retained, needed = sizes(binary, map_file)
        print("linked", build.name, app, "median_ms", round(statistics.median(link_times[build,app]), 3),
              "samples", samples, "elf_bytes", binary.stat().st_size, "sections(total,sdk,other)", byte_counts,
              "retained_sdk_members", retained, "DT_NEEDED", needed)
        if app.startswith("deserialize-"):
            run(binary, fixture)
    if any(p.read_bytes() != contents for p, contents in old_objects.items()):
        raise ValueError("caller object changed")

if __name__ == "__main__":
    project = Path(__file__).resolve().parent
    prefix, work = (Path(arg).resolve() for arg in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=True)
    measure(project, project.parent.parent, prefix, work)
