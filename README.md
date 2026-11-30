# Byzantine Agreement Simulator — Day 1

This milestone implements fault-free OM(0) in C++17. Every general has an ID from `0` to `N - 1`. The commander sends `ATTACK` or `RETREAT` to each lieutenant in one round. After delivery, each lieutenant decides using the value in its own inbox. The run should have `N - 1` attempted sends.

## Build and run

```sh
make
./build/om_sim 4 0 ATTACK
./build/om_sim 3 1 RETREAT
```

In the first run, lieutenants `1`, `2`, and `3` decide `ATTACK` after three sends. In the second run, lieutenants `0` and `2` decide `RETREAT` after two sends. The program prints the sends first, then the decisions and the attempted-send count.

## Read the code

`simulate_om0` in `src/main.cpp` has two loops. The first delivers the commander's value to each lieutenant's inbox. The second reads the received value from each inbox. On Day 2, the inbox will store a value for each sender path, so a lieutenant can distinguish its direct order from the reports it receives in later rounds.
