# MyEMS Pro to Savvy Aviation CSV Notes

This repository documents a compatibility gap between Flybox MyEMS Pro CSV exports
and Savvy Aviation engine data uploads.

The included converter is only a workaround. The preferred long-term outcome is
that either Flybox exports a Savvy-compatible CSV format directly, or Savvy adds
native support for the Flybox MyEMS Pro CSV format.

## What Is Needed

Savvy currently accepts the included `Savvy Accepted Example File.csv`, but does
not accept the raw `MyEMS Pro.csv` export. The main differences appear to be:

- MyEMS Pro adds a device/version metadata line before the actual CSV header.
- MyEMS Pro uses different column names from the Savvy-accepted example format.
- MyEMS Pro uses European/metric-style data in several fields.
- MyEMS Pro may include early rows without valid GPS date, time, latitude, or
  longitude.
- Savvy appears to expect a known avionics/engine monitor CSV layout, such as the
  header used in `Savvy Accepted Example File.csv`.

For Flybox, the most helpful product change would be an export option named
something like `Savvy Aviation CSV` that:

- omits non-CSV metadata lines, or places metadata in a way Savvy ignores safely
- uses stable, documented column names
- includes GPS date/time in an ISO-style field, for example `YYYY-MM-DD HH:MM:SS`
- exports altitude in feet, ground speed in knots, oil pressure in PSI, fuel flow
  in gal/hr, and fuel remaining in gallons when Savvy-compatible output is chosen
- leaves unsupported fields blank rather than using placeholders such as `----`,
  `--/--/--`, or `nan`
- skips rows that do not yet have a valid GPS fix, date, and time

For Savvy, the most helpful product change would be native support for Flybox
MyEMS Pro CSV uploads that:

- ignores the first `MY-EMS,...` metadata line
- recognizes the MyEMS header row beginning with
  `GPS FIX,DATE,UTC,Latitude,Longitude,Altitude,Speed,ENGINE [rpm]`
- accepts dates in `DD/MM/YY` format and UTC time in `HH:MM:SS`
- handles missing GPS rows gracefully
- maps the standard MyEMS engine fields into Savvy's engine analysis fields
- converts units where needed

## Field Mapping Used By This Workaround

The converter maps the main MyEMS Pro values into a Savvy-compatible CSV:

- altitude: meters to feet
- speed: km/h to knots
- oil pressure: bar to PSI
- fuel flow: L/h to gal/hr
- fuel remaining: liters to gallons
- RPM, manifold pressure, voltage, EGT, CHT, fuel pressure, oil temperature, and
  Hobbs time are copied or converted into matching Savvy-compatible columns

Rows without valid GPS date, time, latitude, and longitude are skipped by default.

## Convert MyEMS Pro CSV to Savvy-compatible CSV

This section is the temporary workaround until one of the products supports the
other format directly.

Compile on macOS:

```sh
cc -Wall -Wextra -std=c99 -O2 myems_to_savvy.c -o myems_to_savvy
```

Run:

```sh
./myems_to_savvy "MyEMS Pro.csv" "MyEMS Pro Savvy.csv"
```

If your MyEMS speed is already in knots, add `--speed-knots`:

```sh
./myems_to_savvy "MyEMS Pro.csv" "MyEMS Pro Savvy.csv" --speed-knots
```

Do not use an already-converted Savvy-compatible CSV as the input. The input file must
be the original Flybox MyEMS Pro export.
