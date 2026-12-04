#include <route4me.h>
#include <stddef.h>
#include <stdio.h>

#define STRUCT(name) printf(#name " %zu %zu\n", sizeof(struct name), _Alignof(struct name))
#define FIELD(name, field) printf(#name "." #field " %zu %zu\n", offsetof(struct name, field), sizeof(((struct name *)0)->field))

int main(void)
{
    STRUCT(response_data);
    FIELD(response_data, m_raw_resp);
    FIELD(response_data, m_json_resp);
    FIELD(response_data, m_err_msg);
    FIELD(response_data, m_err_code);

    STRUCT(MapPoint);
    FIELD(MapPoint, lat);
    FIELD(MapPoint, lng);

    STRUCT(Limit);
    FIELD(Limit, offset);
    FIELD(Limit, limit);

    STRUCT(Member);
    FIELD(Member, email);
    FIELD(Member, password1);
    FIELD(Member, password2);
    FIELD(Member, session_guid);
    FIELD(Member, format);
    FIELD(Member, plan);
    FIELD(Member, member_type);
    FIELD(Member, industry);
    FIELD(Member, first_name);
    FIELD(Member, last_name);
    FIELD(Member, check_terms);
    FIELD(Member, device_type);

    STRUCT(ScheduleCalendarQuery);
    FIELD(ScheduleCalendarQuery, date_from_string);
    FIELD(ScheduleCalendarQuery, date_to_string);
    FIELD(ScheduleCalendarQuery, member_id);
    FIELD(ScheduleCalendarQuery, timezone_offset_minutes);
    FIELD(ScheduleCalendarQuery, orders);
    FIELD(ScheduleCalendarQuery, ab);
    FIELD(ScheduleCalendarQuery, routes_count);

    STRUCT(VehicleSort);
    FIELD(VehicleSort, field);
    FIELD(VehicleSort, direction);

    STRUCT(VehiclePageQuery);
    FIELD(VehiclePageQuery, page);
    FIELD(VehiclePageQuery, per_page);
    FIELD(VehiclePageQuery, show);
    FIELD(VehiclePageQuery, search_query);
    FIELD(VehiclePageQuery, sort);
    FIELD(VehiclePageQuery, sort_count);

    STRUCT(VendorQuery);
    FIELD(VendorQuery, vendor_id);
    FIELD(VendorQuery, search);
    FIELD(VendorQuery, feature);
    FIELD(VendorQuery, size);
    FIELD(VendorQuery, country);
    FIELD(VendorQuery, vendor_ids);
    FIELD(VendorQuery, is_integrated);
    FIELD(VendorQuery, page);
    FIELD(VendorQuery, per_page);

    printf("ReqType %zu %d %d %d %d %d\n", sizeof(enum ReqType), REQ_GET, REQ_POST, REQ_PUT, REQ_DELETE, REQ_PATCH);
    printf("RouteDataTableSource %zu %d %d\n", sizeof(enum RouteDataTableSource),
           ROUTE_DATA_TABLE_DEFAULT, ROUTE_DATA_TABLE_FALLBACK);
    return 0;
}
