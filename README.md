# Byzantine Agreement Simulator

The C++17 simulator runs OM(m) over `m + 1` synchronous message rounds. Day 3 adds deterministic faults, configurable omission and tie rules, and JSON Lines traces. Each loyal lieutenant computes its decision from its own inbox.

## Run on Windows PowerShell

With `g++` on your `PATH`, compile and run from the project directory.

```powershell
New-Item -ItemType Directory -Path build -Force | Out-Null
g++ -std=c++17 -Wall -Wextra -Wpedantic src/main.cpp src/om.cpp -o build/om_sim.exe
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
.\build\om_sim.exe 4 0 ATTACK 1
.\build\om_sim.exe 7 0 RETREAT 2
```

## Run on Nova or Linux

```sh
make
./build/om_sim 4 0 ATTACK
./build/om_sim 4 0 ATTACK 1
./build/om_sim 7 0 RETREAT 2
```

The arguments are `N COMMANDER ATTACK|RETREAT [M] [options]`. IDs range from `0` to `N - 1`. The optional depth `M` defaults to `0` and can be at most `N - 2`, leaving a distinct recipient for the last round. The three-argument Day 1 invocation still runs OM(0).

| Run | Sends by round | Total sends | Lieutenant decisions |
|---|---|---:|---|
| `4 0 ATTACK` | 3 | 3 | All `ATTACK` |
| `4 0 ATTACK 1` | 3, 6 | 9 | All `ATTACK` |
| `7 0 RETREAT 2` | 6, 30, 120 | 156 | All `RETREAT` |

## Configure a fault

```sh
./build/om_sim 4 0 ATTACK 1 --byzantine 2 \
  --fault 0,2:1:omit --fault 0,2:3:flip \
  --trace build/day3.jsonl
tail -n 3 build/day3.jsonl
```

Process `2` omits its report to lieutenant `1` and flips its report to lieutenant `3`. The run attempts `9` sends, delivers `8`, and omits `1`. Both loyal lieutenants decide `ATTACK`.

| Option | Meaning |
|---|---|
| `--byzantine IDS` | Comma-separated set of Byzantine IDs. Omit the flag for a fault-free run. |
| `--fault PATH:RECEIVER:ACTION` | Override one send. Repeat for as many sends as needed. |
| `--default VALUE` | Value substituted for an omitted send. Defaults to `RETREAT`. |
| `--tie VALUE` | Value chosen when a majority vote ties. Defaults to `RETREAT`. |
| `--trace FILE` | Write JSON Lines to a file in an existing directory. Defaults to `trace.jsonl`. |
| `--allow-excess-faults` | Permit more than `M` Byzantine processes for exploratory runs. |

The path lists the sender IDs starting at the commander. The last ID must be Byzantine for the override to apply. Each ID on the path is distinct, and the receiver is outside it. Actions are `flip`, `omit`, `ATTACK`, and `RETREAT`. A send without an override uses the commander's input or the forwarder's own receipt. Faults can equivocate by choosing different actions for different recipients on the same path.

For example, a Byzantine commander can send `ATTACK` to lieutenant `1` and `RETREAT` to lieutenant `2` while omitting its send to lieutenant `3`.

```sh
./build/om_sim 4 0 ATTACK 1 --byzantine 0 \
  --fault 0:2:RETREAT --fault 0:3:omit --trace build/equivocation.jsonl
```

All three lieutenants decide `RETREAT` with the default rules. IC1 passes and IC2 is inapplicable because the commander is Byzantine.

## Read the trace

Each run writes metadata first, then one record per attempted send, one decision record per loyal lieutenant, and a summary. An omitted send has `delivered_value: null` and `default_substituted: true`. Its receiver stores the chosen default in its inbox and can forward that value in the next round. Send order is determined by round, sender path, and receiver ID.

| Record | What to check |
|---|---|
| `metadata` | Scenario, fault overrides, default, tie rule, and whether the resilience theorem applies. |
| `send` | Sequence, round, remaining depth, path, sender, receiver, action, and delivered value or omission. |
| `decision` | Lieutenant ID, final value, and the root majority inputs derived from that lieutenant's inbox. |
| `summary` | Attempted, delivered, omitted, expected attempts, and IC1 and IC2. |

IC1 checks that all loyal lieutenants agree. For a loyal commander, IC2 checks that they decide its value. The trace uses `null` for IC2 when the commander is Byzantine. The general guarantee applies with `N >= 3*M + 1` and at most `M` Byzantine processes. A completed simulation can report either verdict. Malformed inputs produce a diagnostic and a nonzero exit status.

## Follow a value through the code

- `src/main.cpp` parses the command line, opens the trace, and prints the summary. `src/om.hpp` defines the scenario and result types.
- `send_round` in `src/om.cpp` generates sender paths with distinct IDs. On path `[0,2]`, process `2` reads `[0]` from its own inbox. The controller applies a configured override before delivery.
- `evaluate` reads one lieutenant's inbox and the public voting rules. At depth `0`, it returns the value at the current path. At a larger depth, it votes across that value and one recursively evaluated value per eligible forwarder.
- At depth `1` with four processes, lieutenant `1` votes across `[0]`, `[0,2]`, and `[0,3]` in its own inbox. At depth `2`, each forwarded report contributes its own majority result to the final vote.

The commander has `N - 1` possible recipients in round 1. Each extension of the path leaves one fewer choice. This gives `6 + 6×5 + 6×5×4 = 156` sends for `N=7, M=2`. The program compares the enumerated count with the expected total.
