#!/usr/bin/env python3
"""Средняя длина серии до сигнала (ARL) одностороннего EWMA «Здоровья» (М8).

Метод — docs/research/REACTION_HEALTH.md, М8; в коде — core/health.h,
kEwmaLambda и kEwmaLimit. z сессий — N(сдвиг, 1); сигнал — E_t ≥ L·σ.

Два способа, чтобы не верить одному:
  * цепь Маркова (Brook, Evans 1972): E — по ячейкам от −6σ до L·σ;
  * Монте-Карло: граница по σ_t (уже в начале) и асимптотическая.

    python3 tools/helpers/ewma_arl.py [--mc]

Нужен numpy. Итог 22 октября 2026 (λ = 0,25): L = 3,0 — ARL0 ≈ 1012
(Монте-Карло 1017–1021), сдвиг 1σ — 11,1, 2σ — 3,6.
"""

import argparse
import math

import numpy as np


def phi(x: float) -> float:
    return 0.5 * math.erfc(-x / math.sqrt(2.0))


def arl_markov(lam: float, limit: float, shift: float = 0.0, cells: int = 600) -> float:
    sigma = math.sqrt(lam / (2.0 - lam))
    high = limit * sigma
    low = -6.0 * sigma
    width = (high - low) / cells
    edges = low + width * np.arange(cells + 1)
    centers = low + width * (np.arange(cells) + 0.5)
    p = np.zeros((cells, cells))
    for i, c in enumerate(centers):
        z = (edges - (1.0 - lam) * c) / lam - shift
        cdf = np.array([phi(v) for v in z])
        p[i] = cdf[1:] - cdf[:-1]
        p[i, 0] += cdf[0]  # ниже −6σ — в нижнюю ячейку
    steps = np.linalg.solve(np.eye(cells) - p, np.ones(cells))
    return float(steps[int((0.0 - low) / width)])


def arl_monte_carlo(lam: float, limit: float, varying: bool, runs: int = 20000,
                    horizon: int = 20000, seed: int = 20261022) -> float:
    rng = np.random.default_rng(seed)
    e = np.zeros(runs)
    alive = np.ones(runs, dtype=bool)
    first = np.full(runs, horizon)
    for t in range(1, horizon + 1):
        e = lam * rng.standard_normal(runs) + (1.0 - lam) * e
        factor = 1.0 - (1.0 - lam) ** (2 * t) if varying else 1.0
        hit = alive & (e >= limit * math.sqrt(lam / (2.0 - lam) * factor))
        first[hit] = t
        alive &= ~hit
        if not alive.any():
            break
    return float(first.mean())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--mc", action="store_true", help="и Монте-Карло (около минуты)")
    args = parser.parse_args()
    lam = 0.25
    for limit in (2.5, 2.7, 2.8, 2.9, 3.0, 3.2):
        print(f"λ={lam} L={limit}: ARL0={arl_markov(lam, limit):.0f}, "
              f"сдвиг 1σ — {arl_markov(lam, limit, 1.0):.1f}, "
              f"2σ — {arl_markov(lam, limit, 2.0):.1f}")
    if args.mc:
        print(f"Монте-Карло, L=3.0: асимптотическая граница — "
              f"{arl_monte_carlo(lam, 3.0, False):.0f}, по σ_t — "
              f"{arl_monte_carlo(lam, 3.0, True):.0f}")


if __name__ == "__main__":
    main()
