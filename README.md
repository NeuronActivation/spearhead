# Stoner Sim

A game built on the [Spear](https://github.com/NeuronActivation/spear) engine.

The engine is a git submodule in `external/spear`, tracking the `game` branch of
[anteroul/spear](https://github.com/anteroul/spear).

## Getting started

```sh
git clone --recurse-submodules git@github.com:NeuronActivation/stoner-sim.git
cd stoner-sim
nix develop            # or install the engine dependencies yourself
cmake -S . -B build -G Ninja
cmake --build build
./build/stoner-sim
```

## Layout

- `src/` game code (every `.cc` file is built)
- `assets/` game assets, available in code through `GAME_ASSETS`
- `external/spear/` the engine

## Updating the engine

```sh
git submodule update --remote external/spear
git commit -am "Bump spear"
```
