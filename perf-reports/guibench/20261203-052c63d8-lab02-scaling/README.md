# guibench menu scaling on lab-02 (commit 052c63d8, counters build)

Menu toggle at 30, 300 and 3000 rows, as merged (class toggle) and with the export menu rendered
conditionally (structural; patch as in `20261203-b65bcab22-menu-structural/structural-menu.patch`).
lab-02: Xeon Silver 4208, shared box, 8 cores pinned, GCC 15.2 RelWithDebInfo, 40 iterations (12 at 3000
rows). Wall includes the frame pacing of the harness; CPU is the UI thread's own time.

| variant | rows | wall ms | UI cpu ms | style nodes resolved | layout input nodes | tree rebuilds |
|---|---:|---:|---:|---:|---:|---:|
| class | 30 | 20.3 | 2.5 | 7 | 11 | 0 |
| class | 300 | 20.5 | 3.2 | 7 | 11 | 0 |
| class | 3000 | 29.0 | 9.6 | 7 | 11 | 0 |
| structural | 30 | 24.0 | 6.0 | 865.5 | 865.5 | 1 |
| structural | 300 | 37.8 | 20.0 | 5185.5 | 5185.5 | 1 |
| structural | 3000 | 222.9 | 206.5 | 48385.5 | 48385.5 | 1 |

Raw output: `scaling.txt`.
