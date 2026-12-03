int route_table(int, char **);
int order(int, char **);
int vehicles(int, char **);
int main(int argc, char **argv)
{
    if (argc < 2)
        return 1;
    switch (argv[1][0]) {
    case 'r': return route_table(argc - 1, argv + 1);
    case 'o': return order(argc - 1, argv + 1);
    case 'v': return vehicles(argc - 1, argv + 1);
    default: return 1;
    }
}
