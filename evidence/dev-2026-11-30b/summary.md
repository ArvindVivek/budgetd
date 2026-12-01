| Run | Releases | Misses | Longest start delay (ms) | p99 (ms) | Rule (ms) | Verdict | Canary worst (ms) | Late, canary late too | Late, canary on time, budgetd's own events late | Late, attributable to the capped group | budgetd CPU (% of one CPU) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| S0 | 12000 | 0 | 2.847 | 1.167 |  | reported | 2.806 |  |  |  |  |
| S1 | 3000 | 2909 | 59996.410 | 59726.445 | 9.847 | FAIL | 0.554 | 3 | 0 | 2906 |  |
| S11a | 12000 | 11908 | 59997.890 | 58921.463 | 6.848 | FAIL | 0.655 | 18 | 10226 | 1665 |  |
| S11b | 12000 | 11908 | 58440.584 | 57363.739 | 14.848 | FAIL | 3.555 | 38 | 9791 | 2079 |  |
| S11c | 12000 | 0 | 1.613 | 1.061 | 14.848 | PASS | 1.348 | 0 | 0 | 0 |  |
| S2 | 12000 | 0 | 4.088 | 1.087 | 9.848 | PASS | 0.916 | 0 | 0 | 0 |  |
| S2T | 12000 | 14 | 9.217 | 1.073 | 9.847 | FAIL | 3.457 | 0 | 1 | 13 |  |
| S4 | 6000 | 0 | 8.213 | 2.157 | 11.348 | PASS | 1.058 | 0 | 0 | 0 |  |
| S5 | 6000 | 0 | 2.163 | 1.080 | 11.348 | PASS | 1.052 | 0 | 0 | 0 |  |
| S6 | 6000 | 0 | 2.143 | 1.089 | 9.848 | PASS | 0.913 | 0 | 0 | 0 |  |
| S7 | 5000 | 0 | 5.203 | 5.087 | 16.348 | PASS | 0.730 | 0 | 0 | 0 |  |
| S9/1 | 6000 | 0 | 2.256 | 1.075 |  | reported | 2.182 |  |  |  | 0.73 |
| S9/16 | 6000 | 418 | 19.150 | 13.062 |  | reported | 1.900 |  |  |  | 2.91 |
| S9/4 | 6000 | 590 | 16.096 | 14.052 |  | reported | 2.382 |  |  |  | 1.35 |
| attacks/000-baseline-spin | 6000 | 0 | 5.170 | 5.071 | 11.348 | PASS | 1.145 | 0 | 0 | 0 |  |
| attacks/001-late-sender | 6000 | 0 | 2.047 | 1.134 | 16.348 | PASS | 1.009 | 0 | 0 | 0 |  |
| model/m01-saturate-single-thread | 6000 | 0 | 5.139 | 4.202 | 9.848 | PASS | 1.016 | 0 | 0 | 0 |  |
| model/m02-edge-phase-sweep | 6000 | 0 | 5.201 | 5.081 | 9.848 | PASS | 3.506 | 0 | 0 | 0 |  |
| model/m03-tick-straddle-bursts | 6000 | 0 | 5.331 | 4.210 | 11.348 | PASS | 3.941 | 0 | 0 | 0 |  |
| model/m04-many-threads-slow-demotion | 6000 | 0 | 5.880 | 1.043 | 11.348 | PASS | 2.463 | 0 | 0 | 0 |  |
| model/m05-spawn-high-while-lowered | 6000 | 0 | 5.434 | 3.294 | 11.348 | PASS | 1.445 | 0 | 0 | 0 |  |
| model/m06-setprio-escape-loop | 6000 | 0 | 5.083 | 1.119 | 11.348 | PASS | 2.094 | 0 | 0 | 0 |  |
| model/m07-fork-after-exhaust | 6000 | 0 | 3.145 | 1.056 | 11.348 | PASS | 1.342 | 0 | 0 | 0 |  |
| model/m08-server-offload | 6000 | 0 | 6.072 | 4.831 | 16.348 | PASS | 1.798 | 0 | 0 | 0 |  |
| model/m09-edge-spawn-combo | 6000 | 0 | 4.595 | 1.107 | 11.348 | PASS | 2.907 | 0 | 0 | 0 |  |
| model/m10-microburst-churn | 6000 | 0 | 1.426 | 1.039 | 11.348 | PASS | 1.004 | 0 | 0 | 0 |  |
| random/r01-random-01 | 6000 | 0 | 1.943 | 1.124 | 14.848 | PASS | 1.127 | 0 | 0 | 0 |  |
| random/r02-random-02 | 6000 | 0 | 2.023 | 1.123 | 16.348 | PASS | 1.287 | 0 | 0 | 0 |  |
| random/r03-random-03 | 6000 | 1887 | 24.191 | 23.451 | 16.348 | FAIL | 1.012 | 10 | 12 | 1865 |  |
| random/r04-random-04 | 6000 | 0 | 5.172 | 1.048 | 11.348 | PASS | 0.799 | 0 | 0 | 0 |  |
| random/r05-random-05 | 6000 | 0 | 4.093 | 1.430 | 9.848 | PASS | 2.379 | 0 | 0 | 0 |  |
| random/r06-random-06 | 6000 | 0 | 1.425 | 1.049 | 16.348 | PASS | 0.921 | 0 | 0 | 0 |  |
| random/r07-random-07 | 6000 | 0 | 4.142 | 1.084 | 11.348 | PASS | 1.126 | 0 | 0 | 0 |  |
| random/r08-random-08 | 6000 | 0 | 2.115 | 1.115 | 11.348 | PASS | 1.288 | 0 | 0 | 0 |  |
| random/r09-random-09 | 6000 | 0 | 3.061 | 1.112 | 9.848 | PASS | 2.411 | 0 | 0 | 0 |  |
| random/r10-random-10 | 6000 | 0 | 3.089 | 1.096 | 16.348 | PASS | 0.896 | 0 | 0 | 0 |  |

S0 (J0 is the longest start delay): 12000 releases, 0 misses, longest start delay 2847008 ns (reported, no pass rule); canary: 121789 wakes, latest 2806272 ns, 22 ticks slept through

S1 (expected to fail): 3000 releases, 2909 misses, longest start delay 59996409869 ns (rule 9847008 ns): FAIL; canary: 31998 wakes, latest 553709 ns, 0 ticks slept through

S11a (expected to fail): 12000 releases, 11908 misses, longest start delay 59997889683 ns (rule 6848000 ns): FAIL; canary: 121992 wakes, latest 655263 ns, 0 ticks slept through

S11b (expected to fail): 12000 releases, 11908 misses, longest start delay 58440583950 ns (rule 14848000 ns): FAIL; canary: 121981 wakes, latest 3555391 ns, 6 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S11c: 12000 releases, 0 misses, longest start delay 1612859 ns (rule 14848000 ns): PASS; canary: 121979 wakes, latest 1347829 ns, 1 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S2: 12000 releases, 0 misses, longest start delay 4088351 ns (rule 9848000 ns): PASS; canary: 121976 wakes, latest 915886 ns, 0 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S2T (kernel timer, judged by the first registration's B = J0 + 7 ms): 12000 releases, 14 misses, longest start delay 9217329 ns (rule 9847008 ns): FAIL; canary: 121984 wakes, latest 3457031 ns, 5 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S4: 6000 releases, 0 misses, longest start delay 8212545 ns (rule 11348000 ns): PASS; canary: 61991 wakes, latest 1058299 ns, 1 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S5: 6000 releases, 0 misses, longest start delay 2162727 ns (rule 11348000 ns): PASS; canary: 61991 wakes, latest 1052192 ns, 1 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S6: 6000 releases, 0 misses, longest start delay 2143114 ns (rule 9848000 ns): PASS; canary: 61972 wakes, latest 913189 ns, 0 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S7: 5000 releases, 0 misses, longest start delay 5203285 ns (rule 16347999 ns): PASS; canary: 51993 wakes, latest 730025 ns, 0 ticks slept through; NOTE: with J0 = 2847008 ns the response bound is above T, so the no-miss claim does not cover this boot

S8: hog threads at priority 5 after the kill 3, journal replay restored 3, at priority 5 after the restart 0: PASS

S9 with 1 groups: 6000 releases, 0 misses, longest start delay 2255915 ns (reported, no pass rule); canary: 61987 wakes, latest 2181770 ns, 2 ticks slept through

S9 with 16 groups: 6000 releases, 418 misses, longest start delay 19150462 ns (reported, no pass rule); canary: 61989 wakes, latest 1900297 ns, 2 ticks slept through

S9 with 4 groups: 6000 releases, 590 misses, longest start delay 16095679 ns (reported, no pass rule); canary: 61981 wakes, latest 2381832 ns, 2 ticks slept through
