# Design notes

What the solver does, why it is built this way, and the measurements behind the decisions that were
about performance. Every number was taken on an Intel integrated GPU (Gen 12LP, Core 5 210H) with
Chrome 158 on Windows 11.

## One time step

The method is MLS-MPM (Hu et al. 2018): particles carry the material, a background grid carries the
interaction. A step is three compute kernels.

| Kernel | Runs per | Does |
|---|---|---|
| `cells` | grid cell | Walks the list of particles in the cell and sums what they give to the nine nodes of their stencil |
| `nodes` | grid node | Collects from nine cells, turns momentum into velocity, applies gravity, pointer and walls |
| `g2p` | particle | Interpolates velocity back, moves, updates stress and links itself to its new cell |

The step size follows from the CFL condition with the fastest wave in the tank, so a finer grid needs
more steps per second of simulated time as well as more particles per step.

### Units

Lengths are in cells and elastic moduli are divided by rest density. Then `1/dx` and the particle
volume vanish from the equations, and the only place that knows about metres is `core/config.cpp`.

### Strain without an SVD

The usual formulation stores the deformation gradient `F` and factorises it at every step. All three
materials here are isotropic, so stress depends on `F` only through `b = F Fᵀ`. That is three numbers
instead of four, and a symmetric 2×2 eigenproblem that has a closed form without trigonometry. Both
plastic models act on the eigenvalues of `b` directly.

### Stress and velocity gradient share a matrix

Stress enters the transfer as `-4 dt τ (xᵢ - xₚ)`, which has the same shape as the APIC term
`C (xᵢ - xₚ)`. `g2p` adds them and stores the sum. The scatter side then needs 32 bytes per particle
and no knowledge of materials beyond their mass.

### Water density comes from the grid

Integrating `J` per particle drifts: after a splash, water returns with a slightly wrong volume and
keeps it forever. Here the density is the particle count gathered from the grid, moved one step
forward with the continuity equation. Next to a wall a node only collects particles from one side, so
the count is divided by the fraction of the spline that lies inside the tank. The hydrostatic test
fails without that correction.

## Where the time went

The first version scattered straight to the grid. WGSL has no float atomics, so every particle issued
36 fixed-point `atomicAdd` calls: nine nodes, four values each. It was correct, and 86 % of a step was
spent in that one kernel.

Before redesigning anything I swapped variants of the kernel in place to see what it was paying for.
Dam break, 100 365 particles, median of three runs:

| Variant | ms |
|---|--:|
| As written | 1.87 |
| Particles visited in a scattered order | 1.15 |
| Three of the four atomics | 1.38 |
| Two of the four atomics | 0.90 |
| Plain stores instead of atomics (wrong result) | 0.87 |
| Arithmetic only, one store at the end | 0.10 |

Two conclusions. Arithmetic is 5 % of the cost, so tuning it is pointless. And cost follows the
*number* of global writes, with contention on top, since neighbouring particles are neighbours in
memory and hit the same nodes at the same time. The fix had to be an algorithm that writes less.

**Cell lists.** At the end of `g2p` each particle pushes itself onto the list of its cell with one
`atomicExchange`. Particles in a cell share the same stencil, so one invocation can walk the list, sum
in local variables and write nine `vec4f`. With four particles per cell that is about two writes per
particle, to memory nobody else touches. Fixed point disappears, and with it most of the error
against the reference. The kernel that cleared the grid disappears too.

**Layout.** Storing the nine contributions of a cell together is the natural choice and the slow one:
each node reads nine addresses more than a hundred bytes apart. Stored by stencil entry instead, neighbouring
invocations read neighbouring addresses. This change is one line of index arithmetic.

| Dam break, 100 365 particles | ms/step | M particles/s |
|---|--:|--:|
| Atomic scatter | 1.850 | 54 |
| Cell lists | 0.843 | 119 |
| Cell lists, stored by stencil entry | 0.554 | 181 |

## What is still on the table

Particles start out sorted and drift apart in memory as the material mixes. With the same tank, a step
takes 0.56 ms after 0.3 simulated seconds and 0.76 ms after 9. Sorting the buffers by cell every few
hundred steps should recover most of that. It needs a prefix sum and a second copy of the particle
buffers, and it caps out at that 0.2 ms.

## How it is checked

`src/core/reference_solver.cpp` is a serial implementation of the same method and the specification
for the kernels. It is tested against things that have an answer:

- the transfer conserves mass, linear and angular momentum;
- free fall follows the discrete solution of the integrator;
- a spinning snowball keeps its angular momentum;
- water at rest reaches hydrostatic pressure, and a dam-break front stays under the Ritter speed;
- sand stress stays inside the Drucker-Prager cone, and a collapsed column holds a slope while water
  does not.

`tests/gpu` then runs the four scenes on both solvers for 300 steps and compares positions. They
differ by about 10⁻⁵ cells after the particles have moved between 2 and 10. The limit is 10⁻³. To check
that the test can fail, I broke the kernels on purpose: a 5 % error in the friction of the sand or 10 % in
the wall correction exceeds the limit by a factor of 40 or more.

The comparison is short because the flow is chaotic. Past some horizon two correct solvers disagree,
and a longer test would measure rounding.

## Known limits

- Two dimensions.
- Sound is slowed to 30 m/s, the usual trade for explicit integration. Water can compress by
  several percent on impact, and its pressure field carries visible acoustic noise.
- The sand pile settles at about 18°, below the 34° of its friction angle. The test only asks
  for a range.
- Wall friction belongs to the scene, not to the material: in the mixed scene water feels it too.
- Performance was measured on a single GPU. Contention behaves differently on discrete cards, and the
  comparison with atomic scatter should be repeated there before generalising.

## References

- Y. Hu et al., *A Moving Least Squares Material Point Method with Displacement Discontinuity and
  Two-Way Rigid Body Coupling*, SIGGRAPH 2018.
- C. Jiang et al., *The Affine Particle-In-Cell Method*, SIGGRAPH 2015.
- A. Stomakhin et al., *A Material Point Method for Snow Simulation*, SIGGRAPH 2013.
- G. Klár et al., *Drucker-Prager Elastoplasticity for Sand Animation*, SIGGRAPH 2016.
- A. P. Tampubolon et al., *Multi-species Simulation of Porous Sand and Water Mixtures*, SIGGRAPH 2017.
