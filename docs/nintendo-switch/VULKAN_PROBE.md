# Protótipo Vulkan no console

26/12/2026, Switch V1, firmware 22.5.0, `sonic4-vulkan.nro` 0.1.0 (`experiments/nintendo-switch/vulkan-probe`).
**35 verificações, nenhuma falha.** Cada teste de desenho lê os pixels de volta e compara.

- GPU: `NVIDIA Tegra X1 (GM20B) (NVK GM20B)`, Vulkan 1.4.363, Mesa 26.3.1, 176 extensões, 2.391 MiB disponíveis, fila única (gráficos, cálculo e cópia).
- O driver avisa que não é uma implementação certificada.
- Os 19 formatos que o renderer do jogo usa são aceitos, inclusive BC1/BC2/BC3 e D24S8.
- Conferidos por pixel: triângulo, transparência, profundidade, estêncil, BC1, BC2, BC3, filtros, mipmaps, ordem BGRA e 200 envios seguidos.
- Limites: push constants 256 bytes, uniform 64 KiB, alinhamento 256, imagem 16384.

| Apresentação | Quadros/s | CPU por quadro (p50/p99) | GPU por quadro (p50/p99) |
|---|---|---|---|
| 1280x720, 300 desenhos | 60,3 | 0,84 / 0,88 ms | 3,77 / 3,88 ms |
| 1920x1080, 300 desenhos | 60,3 | 0,84 / 0,90 ms | 7,87 / 8,04 ms |
| 1280x720, 1.500 desenhos | 60,4 | 3,59 / 3,66 ms | 13,49 / 13,92 ms |

GPU a 307 MHz (modo portátil), 45 a 48 °C, bateria carregando. Shaders simples: não é o custo da cena do jogo.
Os testes duraram 6 e 12 segundos; estabilidade por muitos minutos ainda não foi medida. As camadas de validação não existem aqui.
