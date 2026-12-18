# Artemis II as-flown flight path

The renderer path is derived from NASA/JPL NAIF's reconstructed Artemis II Orion SPK kernels (JSC/FOD/NAV Best Estimated Trajectory, revision F), with the official gap-fill kernel loaded for the short coverage intervals. The CSV is sampled every 30 seconds from NAIF target `-24` relative to Earth (`399`) in `J2000`; positions are metres. The CSV segment column preserves any remaining coverage breaks.

The covered interval is `2026-04-02T01:58:21.397 UTC` through `2026-04-10T23:53:24.643 UTC`. The ISS→Moon scene epoch is the first covered instant, so the simulated Moon/Earth arrangement and the real Orion path share the same date. ISS remains a 420 km, 51.6° reference orbit model; it is not represented as the historical ISS TLE.

Source kernels:

- [Artemis II NAIF SPICE archive](https://naif.jpl.nasa.gov/pub/naif/pds/pds4/artemis2/artemis2_spice/)
- [Archive kernel description](https://naif.jpl.nasa.gov/pub/naif/pds/pds4/artemis2/artemis2_spice/document/spiceds_v001.html)
- [NAIF generic leap-seconds kernel](https://naif.jpl.nasa.gov/pub/naif/generic_kernels/lsk/naif0012.tls)

To regenerate `artemis-ii-as-flown.csv`, install `spiceypy` in the Python environment and run `python tools/convert_artemis2_spk.py` from the project content root. The game reads only the CSV and has no SPICE runtime dependency.
