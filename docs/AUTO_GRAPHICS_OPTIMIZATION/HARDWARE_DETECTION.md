# Detecção de hardware

O launcher lê o aparelho toda vez que abre (`launcher/src/device.rs`). Nenhuma decisão usa o nome do aparelho, do SoC ou da GPU: os nomes só aparecem na tela e identificam o perfil salvo.

| Dado | Linux | Windows | Android |
|---|---|---|---|
| Modelo | DMI (`/sys/class/dmi`) | registro | propriedades do sistema |
| CPU, núcleos, threads | `/proc/cpuinfo`, `/sys` | registro, `GetLogicalProcessorInformation` | `/proc`, `/sys`, propriedade do SoC |
| Frequências | `cpufreq` | registro | `cpufreq`, por grupo de núcleos |
| RAM total e livre | `/proc/meminfo` | `GlobalMemoryStatusEx` | `/proc/meminfo` |
| GPU, driver, versão do Vulkan | Vulkan | Vulkan | Vulkan |
| Memória da GPU | Vulkan, memória local do dispositivo | igual | igual; em celular é a mesma RAM do sistema |
| Várias GPUs | lista do Vulkan, com escolha manual | igual | há uma só |
| Tela | resolução e taxa de atualização | igual | igual |
| MSAA, anisotropia, modos de apresentação | consulta ao driver | igual | igual |

## O que foi lido nos aparelhos de teste

| | Moto G52 | Moto G9 Play | PC |
|---|---|---|---|
| SoC ou CPU | SM6225 (Snapdragon 680) | bengal | Ryzen 7 5700X |
| Núcleos | 8 (4 × 2,40 + 4 × 1,90 GHz) | 8 (4 × 2,00 + 4 × 1,80 GHz) | 8C / 16T |
| GPU | Adreno 610 | Adreno 610 | RTX 5060, 8 GB |
| Vulkan | 1.1.128 | 1.1.128 | 1.4.357 |
| RAM | 3,6 GB | 3,6 GB | 31,3 GB |
| Driver | Adreno 512.502.0 | Adreno 512.502.0 | NVIDIA 620.73.04 |
| Tela | 1080 × 2400, 90 Hz | 720 × 1600, 60 Hz | a da sessão |

Os dois celulares têm a mesma GPU e a mesma versão de driver, mas têm frequências, telas e resultados diferentes. É a razão para medir em vez de consultar uma tabela.

## Limites

- A frequência da GPU não é exposta a aplicativos comuns no Android.
- Orçamento de memória da GPU: em celular o driver devolve a memória compartilhada, que não serve como limite.
- No Windows, a leitura foi compilada, mas ainda não executada em um Windows nativo.
