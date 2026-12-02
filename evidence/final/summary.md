| Run | Releases | Misses | Longest start delay (ms) | p99 (ms) | Rule (ms) | Verdict | Canary worst (ms) | Late, canary late too | Late, canary on time, budgetd's own events late | Late, attributable to the capped group | budgetd CPU (% of one CPU) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| S0 | 60000 | 0 | 4.538 | 0.443 |  | reported | 4.515 |  |  |  |  |
| S1 | 3000 | 2909 | 59996.444 | 59726.519 | 11.538 | FAIL | 0.908 | 6 | 0 | 2903 |  |
| S11a | 12000 | 11908 | 59998.371 | 58921.676 | 8.539 | FAIL | 0.753 | 27 | 8870 | 3011 |  |
| S11b | 12000 | 11908 | 59669.424 | 58592.723 | 16.539 | FAIL | 2.060 | 40 | 10349 | 1519 |  |
| S11c | 12000 | 0 | 3.110 | 0.412 | 16.539 | PASS | 3.763 | 0 | 0 | 0 |  |
| S2 | 60000 | 0 | 1.392 | 0.253 | 15.039 | PASS | 2.208 | 0 | 0 | 0 |  |
| S2T | 12000 | 13 | 11.073 | 0.337 | 11.538 | FAIL | 1.394 | 0 | 1 | 12 |  |
| S4 | 6000 | 0 | 4.070 | 0.484 | 16.539 | PASS | 1.074 | 0 | 0 | 0 |  |
| S5 | 6000 | 0 | 1.406 | 0.326 | 16.539 | PASS | 0.909 | 0 | 0 | 0 |  |
| S6 | 6000 | 0 | 2.021 | 0.340 | 15.039 | PASS | 1.300 | 0 | 0 | 0 |  |
| S7 | 5000 | 0 | 5.169 | 3.375 | 18.039 | PASS | 0.641 | 0 | 0 | 0 |  |
| S9/1 | 6000 | 0 | 1.164 | 0.335 |  | reported | 1.250 |  |  |  | 1.40 |
| S9/16 | 6000 | 1 | 12.354 | 2.424 |  | reported | 1.216 |  |  |  | 4.75 |
| S9/4 | 6000 | 1 | 8.366 | 4.398 |  | reported | 1.517 |  |  |  | 2.07 |
| attacks/000-baseline-spin | 6000 | 0 | 1.509 | 0.454 | 16.539 | PASS | 0.842 | 0 | 0 | 0 |  |
| attacks/001-late-sender | 6000 | 0 | 1.291 | 0.433 | 18.039 | PASS | 0.734 | 0 | 0 | 0 |  |
| attacks/002-long-message-flood | 6000 | 0 | 2.576 | 0.571 | 18.039 | PASS | 1.006 | 0 | 0 | 0 |  |
| model/m01-saturate-single-thread | 6000 | 0 | 1.191 | 0.451 | 15.039 | PASS | 2.180 | 0 | 0 | 0 |  |
| model/m02-edge-phase-sweep | 6000 | 0 | 4.593 | 4.525 | 15.039 | PASS | 1.088 | 0 | 0 | 0 |  |
| model/m03-tick-straddle-bursts | 6000 | 0 | 7.780 | 3.480 | 16.539 | PASS | 1.027 | 0 | 0 | 0 |  |
| model/m04-many-threads-slow-demotion | 6000 | 0 | 1.230 | 0.483 | 16.539 | PASS | 2.316 | 0 | 0 | 0 |  |
| model/m05-spawn-high-while-lowered | 6000 | 0 | 4.261 | 1.049 | 16.539 | PASS | 3.641 | 0 | 0 | 0 |  |
| model/m06-setprio-escape-loop | 6000 | 0 | 3.561 | 1.266 | 16.539 | PASS | 1.195 | 0 | 0 | 0 |  |
| model/m07-fork-after-exhaust | 6000 | 0 | 4.542 | 1.283 | 16.539 | PASS | 1.963 | 0 | 0 | 0 |  |
| model/m08-server-offload | 6000 | 0 | 1.355 | 0.529 | 18.039 | PASS | 0.864 | 0 | 0 | 0 |  |
| model/m09-edge-spawn-combo | 6000 | 0 | 2.243 | 0.732 | 16.539 | PASS | 3.065 | 0 | 0 | 0 |  |
| model/m10-microburst-churn | 6000 | 0 | 4.684 | 0.543 | 16.539 | PASS | 2.003 | 0 | 0 | 0 |  |
| random/r01-random-01 | 6000 | 0 | 1.086 | 0.590 | 16.539 | PASS | 1.191 | 0 | 0 | 0 |  |
| random/r02-random-02 | 6000 | 0 | 2.695 | 0.639 | 18.039 | PASS | 2.155 | 0 | 0 | 0 |  |
| random/r03-random-03 | 6000 | 0 | 2.346 | 0.550 | 18.039 | PASS | 1.213 | 0 | 0 | 0 |  |
| random/r04-random-04 | 6000 | 0 | 1.088 | 0.580 | 16.539 | PASS | 1.104 | 0 | 0 | 0 |  |
| random/r05-random-05 | 6000 | 0 | 1.310 | 0.757 | 15.039 | PASS | 2.652 | 0 | 0 | 0 |  |
| random/r06-random-06 | 6000 | 0 | 4.597 | 0.578 | 18.039 | PASS | 4.080 | 0 | 0 | 0 |  |
| random/r07-random-07 | 6000 | 0 | 3.705 | 0.625 | 16.539 | PASS | 3.681 | 0 | 0 | 0 |  |
| random/r08-random-08 | 6000 | 0 | 2.125 | 1.130 | 16.539 | PASS | 1.208 | 0 | 0 | 0 |  |
| random/r09-random-09 | 6000 | 0 | 3.675 | 0.806 | 15.039 | PASS | 3.908 | 0 | 0 | 0 |  |
| random/r10-random-10 | 6000 | 0 | 1.602 | 0.728 | 18.039 | PASS | 1.099 | 0 | 0 | 0 |  |

Overshoot at exhaustion, from budgetd's `exhausted` events (registered: 1.5 ms, one tick of polling plus the reaction cap; above it, the CPU-0 canary must have been late by at least the excess):

| Run | Exhaustions | Median (ms) | p99 (ms) | Max (ms) | Over the limit | Of those, no late CPU-0 canary | CPU-0 canary worst (ms) |
|---|---|---|---|---|---|---|---|
| S11b | 11320 | 0.476 | 0.781 | 3.871 | 8 | not measured |  |
| S11c | 12002 | 0.475 | 0.727 | 5.219 | 8 | not measured |  |
| S2 | 60010 | 0.920 | 1.017 | 5.510 | 106 | 0 | 7.235 |
| S2T | 11988 | 1.931 | 2.064 | 7.773 | 11695 | not measured |  |
| S4 | 6001 | 0.918 | 1.003 | 4.365 | 6 | not measured |  |
| S5 | 6000 | 0.919 | 1.005 | 1.972 | 8 | not measured |  |
| S6 | 5999 | 0.200 | 0.915 | 3.792 | 5 | not measured |  |
| S7 | 5202 | 0.897 | 1.001 | 4.308 | 11 | not measured |  |
| S9/1 | 601 | 0.925 | 0.999 | 2.340 | 2 | not measured |  |
| S9/16 | 9616 | 0.898 | 0.984 | 6.036 | 11 | not measured |  |
| S9/4 | 2404 | 0.897 | 1.000 | 3.306 | 2 | not measured |  |
| attacks/000-baseline-spin | 6001 | 0.920 | 1.011 | 3.261 | 3 | not measured |  |
| attacks/001-late-sender | 6002 | 0.465 | 0.502 | 1.516 | 1 | not measured |  |
| attacks/002-long-message-flood | 552 | 0.465 | 0.496 | 2.740 | 1 | not measured |  |
| model/m01-saturate-single-thread | 6001 | 0.899 | 1.021 | 3.309 | 10 | not measured |  |
| model/m02-edge-phase-sweep | 2693 | 0.920 | 1.040 | 2.005 | 6 | not measured |  |
| model/m03-tick-straddle-bursts | 6001 | 0.896 | 0.989 | 5.051 | 7 | not measured |  |
| model/m04-many-threads-slow-demotion | 6001 | 0.909 | 0.990 | 2.947 | 8 | not measured |  |
| model/m05-spawn-high-while-lowered | 163 | 0.811 | 0.996 | 1.389 | 0 | not measured |  |
| model/m06-setprio-escape-loop | 6001 | 0.920 | 1.014 | 4.510 | 18 | not measured |  |
| model/m07-fork-after-exhaust | 6000 | 0.912 | 0.999 | 4.314 | 6 | not measured |  |
| model/m08-server-offload | 6002 | 0.445 | 1.403 | 2.818 | 8 | not measured |  |
| model/m09-edge-spawn-combo | 239 | 0.907 | 1.009 | 1.282 | 0 | not measured |  |
| model/m10-microburst-churn | 6000 | 0.906 | 0.999 | 2.775 | 3 | not measured |  |
| random/r01-random-01 | 6 | 0.427 | 0.517 | 0.517 | 0 | not measured |  |
| random/r02-random-02 | 286 | 0.472 | 1.477 | 1.488 | 0 | not measured |  |
| random/r03-random-03 | 6283 | 0.465 | 1.376 | 1.875 | 19 | not measured |  |
| random/r04-random-04 | 6001 | 0.001 | 0.048 | 2.910 | 1 | not measured |  |
| random/r05-random-05 | 2 | 0.000 | 0.136 | 0.136 | 0 | not measured |  |
| random/r06-random-06 | 6000 | 1.452 | 1.541 | 4.103 | 203 | not measured |  |
| random/r07-random-07 | 5713 | 0.841 | 1.115 | 2.005 | 7 | not measured |  |
| random/r08-random-08 | 16 | 0.000 | 0.001 | 0.001 | 0 | not measured |  |
| random/r09-random-09 | 2 | 0.000 | 0.000 | 0.000 | 0 | not measured |  |
| random/r10-random-10 | 133 | 0.452 | 0.536 | 1.003 | 0 | not measured |  |

S0 (J0 is the longest start delay): 60000 releases, 0 misses, longest start delay 4538477 ns (reported, no pass rule); canary: 600403 wakes, latest 4515268 ns, 246 ticks slept through

S1 (expected to fail): 3000 releases, 2909 misses, longest start delay 59996443793 ns (rule 11538477 ns): FAIL; canary: 31993 wakes, latest 908278 ns, 0 ticks slept through

S11a (expected to fail): 12000 releases, 11908 misses, longest start delay 59998371498 ns (rule 8539000 ns): FAIL; canary: 121989 wakes, latest 752617 ns, 0 ticks slept through

S11b (expected to fail): 12000 releases, 11908 misses, longest start delay 59669424038 ns (rule 16539000 ns): FAIL; canary: 121986 wakes, latest 2059987 ns, 4 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S11c: 12000 releases, 0 misses, longest start delay 3109998 ns (rule 16539000 ns): PASS; canary: 121975 wakes, latest 3762837 ns, 5 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S2: 60000 releases, 0 misses, longest start delay 1391582 ns (rule 15039000 ns): PASS; canary: 601865 wakes, latest 2207980 ns, 15 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S2T (kernel timer, judged by the first registration's B = J0 + 7 ms): 12000 releases, 13 misses, longest start delay 11072690 ns (rule 11538477 ns): FAIL; canary: 121972 wakes, latest 1394494 ns, 3 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S4: 6000 releases, 0 misses, longest start delay 4070427 ns (rule 16539000 ns): PASS; canary: 61993 wakes, latest 1074495 ns, 1 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S5: 6000 releases, 0 misses, longest start delay 1405528 ns (rule 16539000 ns): PASS; canary: 61984 wakes, latest 909011 ns, 0 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S6: 6000 releases, 0 misses, longest start delay 2021176 ns (rule 15039000 ns): PASS; canary: 61981 wakes, latest 1299622 ns, 2 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S7: 5000 releases, 0 misses, longest start delay 5168855 ns (rule 18039000 ns): PASS; canary: 51999 wakes, latest 640931 ns, 0 ticks slept through; NOTE: with J0 = 4538477 ns the response bound is above T, so the no-miss claim does not cover this boot

S8: hog threads at priority 5 after the kill 3, journal replay restored 3, at priority 5 after the restart 0: PASS

S9 with 1 groups: 6000 releases, 0 misses, longest start delay 1163519 ns (reported, no pass rule); canary: 61978 wakes, latest 1249846 ns, 3 ticks slept through

S9 with 16 groups: 6000 releases, 1 misses, longest start delay 12354227 ns (reported, no pass rule); canary: 61994 wakes, latest 1216361 ns, 1 ticks slept through

S9 with 4 groups: 6000 releases, 1 misses, longest start delay 8366316 ns (reported, no pass rule); canary: 61968 wakes, latest 1517414 ns, 4 ticks slept through
