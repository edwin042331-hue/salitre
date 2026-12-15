# Salitre

Agua, arena y nieve que se empujan entre sí en tiempo real, simuladas en la GPU con compute shaders de
WebGPU y un host en C++20 compilado a WebAssembly.

**[Abrir la demo](https://edwin042331-hue.github.io/salitre/)** (necesita un navegador con WebGPU, como
Chrome o Edge) · [English version](README.md)

![El agua sube por un montón de arena mientras una bola de nieve baja por el otro lado](docs/media/mixed.webp)

## Qué trae

- Un solver MLS-MPM en tres kernels WGSL: una sola operación atómica por partícula y paso, sin punto fijo.
- Tres materiales en la misma malla: agua débilmente compresible, arena Drucker-Prager y nieve que se
  compacta y endurece.
- Un host en C++20 que maneja el dispositivo, el ritmo de los cuadros, el perfilador y el render. Las
  partículas se dibujan directo desde sus buffers y nunca vuelven a la CPU.
- Un solver de referencia en C++, probado contra leyes físicas. El CI compara los kernels con él en
  cada pull request.

## Rendimiento

Tiempo por paso en una GPU **integrada** Intel (Gen 12LP), mediana de cinco corridas, antes y después de
cambiar las escrituras atómicas por listas de partículas por celda:

| Escena | Partículas | Antes | Después | |
|---|--:|--:|--:|--:|
| Rotura de presa | 43,040 | 0.836 ms | 0.262 ms | 3.2× |
| Rotura de presa | 100,365 | 1.850 ms | 0.554 ms | 3.3× |
| Rotura de presa | 230,950 | 4.282 ms | 1.338 ms | 3.2× |
| Columna de arena | 52,540 | 1.174 ms | 0.431 ms | 2.7× |
| Choque de nieve | 74,932 | 1.954 ms | 0.529 ms | 3.7× |
| Los tres | 97,168 | 1.868 ms | 0.618 ms | 3.0× |

En resolución media, con unas 43 mil partículas, la rotura de presa corre en tiempo real a 60 cuadros
por segundo en esa máquina. Las resoluciones mayores necesitan más pasos y más cortos, así que se ven en
cámara lenta.

En [docs/DESIGN.md](docs/DESIGN.md) (en inglés) está cómo se encontró el cuello de botella, las decisiones
de diseño y los límites conocidos. Las instrucciones de compilación están en el [README en inglés](README.md#build).

## Licencia

[MIT](LICENSE) © 2026 Edwin Villa
