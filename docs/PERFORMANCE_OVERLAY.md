# Overlay de desempenho

Painel com FPS, tempo de quadro e uso do hardware por cima do jogo, no estilo do
MangoHud. Uma única implementação, em `runtime/common/perf_overlay/`, atende
Linux, Windows e Android; o launcher usa o mesmo código para a prévia.

## Uso

| | Mostrar ou ocultar durante o jogo |
|---|---|
| Linux e Windows | **Shift+F3** (configurável); ou Esc → "Mostrar/Ocultar overlay de desempenho" |
| Android | **Toque duplo com dois dedos**, fora dos botões de toque; ou MENU (ou Voltar) → "Mostrar/Ocultar overlay de desempenho" |
| Switch | **Toque duplo com dois dedos**; ou MENU (ou + e − juntos) → a mesma opção |

A escolha vale na hora e fica salva para a próxima vez. O launcher tem a página
**Overlay de Desempenho**, com prévia real, posição, tamanho, opacidade, cores,
métricas, atalho e "Restaurar padrões". Mudanças feitas ali valem também para um
jogo já aberto, em até meio segundo.

Padrões: desligado, canto superior direito, tamanho 100 %, fundo a 60 %, todas as
métricas. Expandido no PC e compacto (uma linha) no Android.

## O que aparece

| Métrica | Linux | Windows | Android |
|---|---|---|---|
| FPS, ms, mín./média/máx., gráfico | quadros apresentados | quadros apresentados | quadros apresentados |
| CPU | sistema inteiro (`/proc/stat`) | sistema inteiro (`GetSystemTimes`) | só o jogo, sobre todos os núcleos¹ |
| GPU | NVML, sysfs do amdgpu ou fdinfo do DRM | NVML ou contador "GPU Engine" | sysfs da Adreno/Mali; senão, marcas de tempo do Vulkan² |
| RAM | do processo | do processo | do processo |
| VRAM | Vulkan (`VK_EXT_memory_budget`)³ | Vulkan (idem)³ | Vulkan (idem) |
| Temperatura da CPU | hwmon | não há API pública | zona térmica, se o aparelho deixar ler |
| Temperatura da GPU | NVML ou hwmon | NVML | zona térmica, se o aparelho deixar ler |
| Temperatura da bateria | – | – | sim |
| Resolução, limite de FPS, taxa da tela | sim | sim | sim |

1. O Android não deixa um aplicativo ler o uso total da CPU.
2. Alguns aparelhos não oferecem nenhuma das duas. É o caso do Tectoy 5029Y
   (PowerVR GE8320), que não tem marcas de tempo na fila gráfica.
3. Com OpenGL não há leitura de VRAM.

Uma leitura indisponível nunca aparece como zero: ela some, ou vira **N/A** se a
opção correspondente estiver marcada. Um traço (–) quer dizer "ainda medindo".

"Mín." e "máx." são a pior e a melhor média de meio segundo no último minuto, e não
quadros isolados.
O FPS conta quadros entregues à tela com sucesso, e não os 59,94 passos da
simulação. O overlay só lê `frame_clock_present_fps()`; o sistema descrito em
[FRAME_TIMING.md](FRAME_TIMING.md) não foi alterado.

## Arquivo de configuração

`perf_overlay.conf`, texto `chave = valor`, compartilhado por launcher e runtime:

- PC: pasta `Config` dos dados do launcher.
- Android: `files/perf_overlay.conf`.

O launcher informa o caminho em `PS3RECOMP_OVERLAY_CONFIG`. O runtime relê o
arquivo quando ele muda e só reescreve a linha `enabled`. Sem a variável,
`PS3RECOMP_OVERLAY=1` mostra o painel com os valores padrão.

| Chave | Valores |
|---|---|
| `enabled`, `show_unavailable`, `gesture` | `0` ou `1` |
| `layout` | `expanded`, `compact` |
| `position` | `top-left`, `top-right`, `bottom-left`, `bottom-right` |
| `scale` | `0.5` a `2.0`, sobre o tamanho automático |
| `opacity` | `0.0` a `1.0` |
| `metrics` | lista: `fps, frametime, stats, graph, cpu, gpu, ram, vram, temps, resolution, limit, refresh` |
| `hotkey` | ex.: `Shift+F3`, `Ctrl+Alt+O`, `none` |
| `color_text`, `color_background`, `color_fps`, `color_cpu`, `color_gpu`, `color_memory` | `RRGGBB` |

## Como funciona

```
thread do overlay (baixa prioridade)            quem apresenta o quadro
  lê sensores     a cada 500 ms                   perf_overlay_presented()  (contador)
  relê o arquivo  a cada 500 ms                   perf_overlay_acquire()    (trylock)
  desenha a imagem a cada 100 ms  ──imagem──►     copia só quando há imagem nova
                   (200 ms no Android)
```

| Arquivo | Papel |
|---|---|
| `perf_panel.*` | configuração, medidas e desenho do painel em memória; sem estado, também compilado no launcher |
| `perf_metrics.*` | leituras de cada sistema |
| `perf_overlay.*` | a thread, estatísticas, posição e a API chamada pelos backends |
| `perf_overlay_host.h` | teclas e taxa da tela em SDL e Win32 |
| `perf_overlay_vk.*`, `shaders/` | exibição em Vulkan (Linux, Windows) |
| `perf_overlay_gl.h` | exibição em OpenGL 3.3 (Linux, Windows) |
| `PerfOverlay.java` | exibição e gesto no Android |
| `perf_overlay_font.h` | fonte Inter (OFL), gerada por `tools/build_font.py` |

A thread do jogo nunca espera pela do overlay, não consulta o sistema e não
aloca. Se a imagem estiver em uso, a anterior continua na tela.

O painel é desenhado na imagem da janela, depois do jogo e já na resolução de
saída: não muda proporção, escala nem imagem do jogo. O tamanho do texto
acompanha a resolução e, no Android, a densidade da tela. A posição é recalculada
a cada mudança de tamanho.

### Por que o Android é diferente

Em GPU de blocos (tiles), qualquer passe de renderização a mais sobre a imagem da
janela custa caro. No Tectoy, foi cerca de 1 ms por quadro (56,8 → 53,9 FPS na
tela de título). Por isso, no Android o mesmo painel é entregue a uma `View`, na
camada de interface que o sistema já coloca por cima do jogo.

O gesto usa dois dedos porque vários fabricantes reservam três para captura de
tela e cancelam o toque no aplicativo.

## Testes

```bash
cmake -S runtime/linux/ps3-native -B <build> -DPS3RECOMP_BUILD_TESTS=ON ...
ninja -C <build> test_perf_overlay && <build>/test_perf_overlay
cd launcher && cargo test perf_overlay
```

Verificado em 23/12/2026:

| Onde | O quê |
|---|---|
| Linux, RTX 5060, Vulkan e OpenGL | aparência, atalho, arquivo ao vivo, quatro cantos, redimensionamento, 800×600 até 3440×1440 e 3840×2160 de render (em janela de até 1920×1008) |
| Windows, sob Wine | Vulkan e OpenGL, aparência, atalho (inclusive F10 e com Alt), persistência |
| Tectoy 5029Y (Android 10) | aparência, menu, gesto, persistência, leituras |
| Moto G42 (Android 16) | aparência, gesto, leituras (GPU pelas marcas de tempo), temperaturas, página do launcher |

Custo medido:

| Onde | Sem overlay | Com overlay |
|---|---|---|
| Linux, 1080p sem limite | ~366 FPS | ~382 FPS (diferença dentro do ruído; ~1 % de um núcleo a mais) |
| Tectoy, tela de título | 56,9 FPS (17,59 ms) | 56,3 FPS (17,77 ms) |
| Moto G42, tela de título | 59,8 FPS | 59,6 FPS |

## Limitações

- A VRAM não apareceu em nenhum dos dois celulares testados.
- O Windows foi testado no Wine, não em uma instalação real. NVML e o contador
  "GPU Engine" ainda precisam ser vistos ali.
- Não há temperatura da CPU no Windows.
- Atalhos reservados pelo sistema não chegam ao jogo (Ctrl+F9 e Alt+F3 no KDE).
- Os rótulos do painel são em inglês e curtos (CPU, RAM, AVG); a página do
  launcher está nos 16 idiomas.
