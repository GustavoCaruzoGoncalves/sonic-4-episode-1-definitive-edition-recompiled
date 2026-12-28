# Implementação

| Parte | Onde | Compartilhada |
|---|---|---|
| Detecção | `launcher/src/device.rs` | interface única, leitura por sistema |
| Busca, seleção e perfil | `launcher/src/auto_graphics.rs` | sim |
| Tela | `launcher/src/ui/auto_graphics.rs` | sim |
| Controle e estatística | `runtime/common/auto_graphics/auto_control.c` | sim |
| Medição, calor, memória, relatório | `runtime/common/auto_graphics/auto_graphics.c` | sim |
| Gravação do benchmark | `runtime/common/auto_graphics/auto_bench.c` | sim |
| Troca de resolução | `rsx_vulkan_backend.c` de cada runtime | mesmas regras, código de cada renderizador |

## Entre launcher e jogo

| Variável | Uso |
|---|---|
| `PS3RECOMP_AUTO_RES` | liga a dinâmica |
| `PS3RECOMP_AUTO_RES_START`, `_MIN`, `_MAX` | altura inicial e limites |
| `PS3RECOMP_AUTO_LOAD` | carga alvo da GPU, em % |
| `PS3RECOMP_AUTO_BENCH` | gravação a jogar; fecha o jogo no fim |
| `PS3RECOMP_AUTO_REPORT` | arquivo JSON com o resultado |

## Por plataforma

- **Linux e Windows:** o jogo original desenha em 720p ou 1080p. O automático muda o tamanho dos alvos, não da janela.
- **Android:** o valor vale para a cena e para a imagem final. A busca continua se o Android encerrar o launcher enquanto o jogo está na frente.
- **OpenGL (PC):** sem automático; o menu avisa que é preciso Vulkan.
- **Nintendo Switch:** nada muda. O módulo só entra na compilação com `PS3RECOMP_AUTO_GRAPHICS`, que o Switch não define, e a tela fica fora do launcher dele.
