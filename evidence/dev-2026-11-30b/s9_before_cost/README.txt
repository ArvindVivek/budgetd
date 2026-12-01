S9 on the guest with the build before the periodic wake timer and the kept /proc descriptors (commit e17da9f plus the S9
budget fix), boot of 2026-12-01 about 06:37 guest time, development numbers. budgetd's CPU in the 50 s between the two
`pidin times` snapshots: 1 group 1.096 s (2.19%), 4 groups 1.933 s (3.87%), 16 groups 4.789 s (9.58%).
The same scenario with the current build is in ../S9/: 0.73%, 1.35%, 2.91%.
