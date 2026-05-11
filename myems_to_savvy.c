#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINE 8192
#define MAX_FIELDS 160

static const char *SAVVY_HEADER =
    "Session Time,GPS Fix Quality,Number of Satellites,GPS Date & Time,Latitude (deg),Longitude (deg),GPS Altitude (feet),Ground Speed (knots),Ground Track (deg),Mag Var (deg),Cross Track Error (NM),Destination Waypoint ID,Range to Destination (NM),Bearing to Destination (deg),System Time,Pitch (deg),Roll (deg),Magnetic Heading (deg),Indicated Airspeed (knots),Pressure Altitude (ft),Turn Rate (deg/s),Lateral Accel (g),Vertical Accel(g),Angle of Attack (%),Vertical Speed (ft/min),OAT (deg C),True Airspeed (knots),Barometer Setting (inHg),Density Altitude (ft),Wind Direction (deg),Wind Speed (knots),Heading Bug (deg),Altitude Bug (ft),Airspeed Bug (knots),Vertical Speed Bug (ft/min),Course (deg),CDI Source Type,CDI Source Port,CDI Scale (NM),CDI Deflection (%),Glideslope (%),AP Engaged,AP Roll Mode,AP Roll Force,AP Roll Position (steps),AP Roll Slip (bool),AP Pitch Force,AP Pitch Position (steps),AP Pitch Slip (bool),AP Yaw Force,AP Yaw Position,AP Yaw Slip (bool),Transponder Status,Transponder Reply (bool),Transponder Identing (bool),Transponder Code (octal),Oil Pressure (PSI),Oil Temp (deg C),RPM L,RPM R,Manifold Pressure (inHg),Fuel Flow 1 (gal/hr),Fuel Flow 2 (gal/hr),Total Fuel Flow (gal/hr),Fuel Pressure (PSI),Fuel Level L (gal),Fuel Level R (gal),Fuel Remaining (gal),Volts 1,Volts 2,Amps,Hobbs Time,Tach Time,Thermocouple 1 (deg C),Thermocouple 2 (deg C),Thermocouple 3 (deg C),Thermocouple 4 (deg C),Thermocouple 5 (deg C),Thermocouple 6 (deg C),Thermocouple 7 (deg C),Thermocouple 8 (deg C),Thermocouple 9 (deg C),EGT 2 (deg C),Thermocouple 11 (deg C),EGT 1 (deg C),Thermocouple 13 (deg C),Thermocouple 14 (deg C),CHT 1 TEMPERATURE (deg C),CHT 2 TEMPERATURE (deg C),ELEV POSITION (%),FUEL PRESSURE (PSI),PHEAT CONTACT (V),GP Input 6,GP Input 7,GP Input 8,GP Input 9,GP Input 10,OIL PRESSURE (PSI),OIL TEMPERATURE (deg C),GP Input 13,Contacts,Percent Power,EGT Leaning State,";

static char *trim(char *s)
{
    char *end;

    while (isspace((unsigned char)*s)) {
        s++;
    }
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    return s;
}

static int parse_csv_line(char *line, char **fields, int max_fields)
{
    int n = 0;
    char *p = line;

    while (*p && n < max_fields) {
        fields[n++] = p;
        while (*p && *p != ',') {
            p++;
        }
        if (*p == ',') {
            *p++ = '\0';
        }
    }
    return n;
}

static int is_missing(const char *s)
{
    return s == NULL || *s == '\0' || strcmp(s, "----") == 0 ||
           strcmp(s, "--/--/--") == 0 || strcmp(s, "--:--:--") == 0 ||
           strcmp(s, "nan") == 0 || strcmp(s, "NaN") == 0;
}

static int read_double(const char *s, double *out)
{
    char *end = NULL;

    if (is_missing(s)) {
        return 0;
    }
    errno = 0;
    *out = strtod(s, &end);
    return errno == 0 && end != s;
}

static int read_hms(const char *s, int *hh, int *mm, int *ss)
{
    return !is_missing(s) && sscanf(s, "%d:%d:%d", hh, mm, ss) == 3;
}

static int read_date(const char *s, int *yyyy, int *mm, int *dd)
{
    int yy;

    if (is_missing(s) || sscanf(s, "%d/%d/%d", dd, mm, &yy) != 3) {
        return 0;
    }
    *yyyy = yy >= 70 ? 1900 + yy : 2000 + yy;
    return 1;
}

static double hobbs_hours(const char *s)
{
    int h, m;

    if (is_missing(s) || sscanf(s, "%d:%d", &h, &m) != 2) {
        return 0.0;
    }
    return (double)h + (double)m / 60.0;
}

static long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    {
        const long era = (y >= 0 ? y : y - 399) / 400;
        const unsigned yoe = (unsigned)(y - era * 400);
        const unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
        const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097L + (long)doe - 719468L;
    }
}

static void put_field(FILE *out, int *col, int target, const char *value)
{
    while (*col < target) {
        fputc(',', out);
        (*col)++;
    }
    fputs(value, out);
}

static void put_double(FILE *out, int *col, int target, double value, int decimals)
{
    char buf[64];

    snprintf(buf, sizeof(buf), "%.*f", decimals, value);
    put_field(out, col, target, buf);
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s input.csv output.csv [--speed-knots] [--keep-nogps]\n"
            "\n"
            "Default assumptions:\n"
            "  - MyEMS altitude is meters and is converted to feet.\n"
            "  - MyEMS speed is km/h and is converted to knots.\n"
            "  - Invalid GPS/date rows are skipped.\n",
            prog);
}

static int starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

int main(int argc, char **argv)
{
    FILE *in;
    FILE *out;
    char line[MAX_LINE];
    char *fields[MAX_FIELDS];
    int wrote = 0;
    int skipped = 0;
    int speed_is_knots = 0;
    int keep_nogps = 0;
    int i;
    int have_first_time = 0;
    long first_timestamp = 0;

    if (argc < 3) {
        usage(argv[0]);
        return 2;
    }
    for (i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--speed-knots") == 0) {
            speed_is_knots = 1;
        } else if (strcmp(argv[i], "--keep-nogps") == 0) {
            keep_nogps = 1;
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    in = fopen(argv[1], "r");
    if (!in) {
        perror(argv[1]);
        return 1;
    }

    if (!fgets(line, sizeof(line), in)) {
        fprintf(stderr, "Input file is empty: %s\n", argv[1]);
        fclose(in);
        return 1;
    }
    line[strcspn(line, "\r\n")] = '\0';
    if (!starts_with(line, "MY-EMS,")) {
        if (starts_with(line, "Session Time,")) {
            fprintf(stderr,
                    "Input looks like an already-converted Savvy-compatible CSV.\n"
                    "Use the original MyEMS export as input, for example:\n"
                    "  %s \"MyEMS Pro.csv\" \"MyEMS Pro Savvy.csv\"\n",
                    argv[0]);
        } else {
            fprintf(stderr,
                    "Input does not look like a MyEMS Pro export. Expected first line to start with \"MY-EMS,\".\n");
        }
        fclose(in);
        return 1;
    }

    if (!fgets(line, sizeof(line), in)) {
        fprintf(stderr, "Input is missing the MyEMS header row: %s\n", argv[1]);
        fclose(in);
        return 1;
    }
    line[strcspn(line, "\r\n")] = '\0';
    if (!starts_with(line, "GPS FIX,DATE,UTC,Latitude,Longitude,Altitude,Speed,ENGINE [rpm]")) {
        fprintf(stderr, "Input has an unexpected MyEMS header row.\n");
        fclose(in);
        return 1;
    }

    out = fopen(argv[2], "w");
    if (!out) {
        perror(argv[2]);
        fclose(in);
        return 1;
    }

    fprintf(out, "%s\n", SAVVY_HEADER);

    while (fgets(line, sizeof(line), in)) {
        int n;
        int yyyy = 0, mo = 0, dd = 0, hh = 0, mi = 0, ss = 0;
        int valid_date, valid_time, valid_gps;
        long timestamp = 0;
        double value;
        int col = 1;
        char date_time[32] = "";
        char system_time[16] = "";

        line[strcspn(line, "\r\n")] = '\0';
        n = parse_csv_line(line, fields, MAX_FIELDS);
        for (i = 0; i < n; i++) {
            fields[i] = trim(fields[i]);
        }

        if (n < 52) {
            continue;
        }

        valid_date = read_date(fields[1], &yyyy, &mo, &dd);
        valid_time = read_hms(fields[2], &hh, &mi, &ss);
        valid_gps = valid_date && valid_time && !is_missing(fields[3]) &&
                    !is_missing(fields[4]) && strcmp(fields[3], "nan") != 0 &&
                    strcmp(fields[4], "nan") != 0;

        if (!valid_gps && !keep_nogps) {
            skipped++;
            continue;
        }

        if (valid_date && valid_time) {
            snprintf(date_time, sizeof(date_time), "%04d-%02d-%02d %02d:%02d:%02d",
                     yyyy, mo, dd, hh, mi, ss);
            snprintf(system_time, sizeof(system_time), "%02d:%02d:%02d", hh, mi, ss);
            timestamp = days_from_civil(yyyy, mo, dd) * 86400L +
                        (long)hh * 3600L + (long)mi * 60L + (long)ss;
            if (!have_first_time) {
                first_timestamp = timestamp;
                have_first_time = 1;
            }
        }

        put_double(out, &col, 1, have_first_time ? (double)(timestamp - first_timestamp) : (double)wrote, 0);
        put_field(out, &col, 2, valid_gps ? fields[0] : "");
        put_field(out, &col, 3, "");
        put_field(out, &col, 4, date_time);
        put_field(out, &col, 5, valid_gps ? fields[3] : "");
        put_field(out, &col, 6, valid_gps ? fields[4] : "");
        if (read_double(fields[5], &value)) put_double(out, &col, 7, value * 3.280839895, 0);
        if (read_double(fields[6], &value)) put_double(out, &col, 8, speed_is_knots ? value : value * 0.539956803, 1);
        put_field(out, &col, 15, system_time);

        if (read_double(fields[14], &value)) put_double(out, &col, 57, value * 14.5037738, 1);
        if (read_double(fields[10], &value)) put_double(out, &col, 58, value, 0);
        put_field(out, &col, 59, fields[7]);
        put_field(out, &col, 60, fields[7]);
        put_field(out, &col, 61, fields[9]);
        if (read_double(fields[42], &value)) {
            put_double(out, &col, 62, value * 0.264172052, 2);
            put_field(out, &col, 63, "");
            put_double(out, &col, 64, value * 0.264172052, 2);
        }
        if (read_double(fields[21], &value)) put_double(out, &col, 65, value, 1);
        if (read_double(fields[43], &value)) put_double(out, &col, 68, value * 0.264172052, 1);
        put_field(out, &col, 69, fields[25]);
        put_double(out, &col, 72, hobbs_hours(fields[51]), 2);

        put_field(out, &col, 83, fields[31]);
        put_field(out, &col, 85, fields[28]);
        put_field(out, &col, 88, fields[34]);
        put_field(out, &col, 89, fields[38]);
        put_field(out, &col, 91, fields[21]);
        if (read_double(fields[14], &value)) put_double(out, &col, 98, value * 14.5037738, 1);
        put_field(out, &col, 99, fields[10]);
        put_field(out, &col, 104, "");
        fputc('\n', out);
        wrote++;
    }

    fclose(in);
    fclose(out);
    fprintf(stderr, "Wrote %d Savvy-compatible rows. Skipped %d invalid GPS rows.\n",
            wrote, skipped);
    return 0;
}
