# Switch e Android: recurso por recurso (jogo)

As telas do launcher têm tabela própria em [LAUNCHER.md](LAUNCHER.md).

- **Testado**: visto funcionando no console.
- **Compilado**: escrito e no programa, ainda sem prova no console.
- **Falta**: não existe ainda.

| Recurso | Android | Switch | Estado |
|---|---|---|---|
| Código do jogo e runtime | AOT ARM64, Clang com PGO e ThinLTO | O mesmo código, Clang com PGO | Testado; ThinLTO medido no Switch e sem ganho |
| Vídeo | Vulkan do aparelho | Vulkan pelo NVK | Testado |
| Velocidade constante com queda de FPS | sim | sim | Testado: 59,95 passos/s |
| Resolução interna | 1080p; 3D em 720p nas GPUs fracas | 720p no portátil, 1080p na dock, troca durante o jogo | Testado com dock simulada; falta a dock real |
| Formatos de tela largos e recorte da câmera | sim | Só 16:9 | Não se aplica: a tela e a dock são 16:9. A opção é aceita |
| Filtro, anisotropia, modo de apresentação, limite de FPS | `bench.env` | `play.env`, mesmas chaves | Compilado |
| Som | SDL | Saída própria do console | Testado pelo usuário: em dia; falha quando o FPS cai |
| Mudo | `PS3_MUTE` | igual | Compilado |
| Controles físicos | SDL | Portátil, Joy-Con em par, Pro Controller | Testado com teclas enviadas pelo PC; falta com as mãos |
| Vibração do jogo | sim, não sentida com um controle real | sim | Pedidos do jogo chegam ao controle; falta sentir na mão |
| Toque: botões, direcional, analógico, multitoque | sim | sim, mesmas imagens, posições e áreas | Testado com toque simulado |
| Toque: esconder ao usar o controle, reaparecer, atalho | não | sim | Testado |
| Menu rápido, com volta ao launcher | MENU, Voltar ou Start+Select | MENU, ou + e − juntos | Testado pelo usuário |
| Conta na tela de título | mesmo código | mesmo código; a conta segue o usuário do console | Testado pelo usuário; no console, 38 ms do botão ao desenho |
| Toque: opções e edição | menu rápido e tela de opções | iguais, em 16 idiomas; botão do controle fecha | Testado; redimensionar com dois dedos: só no PC |
| Toque: vibração | opção, desligada por padrão | opção, desligada por padrão a pedido do usuário | Testado pelo usuário |
| Painel de desempenho | dois toques com dois dedos | igual | Testado; CPU, RAM e temperatura compilados |
| Painel: temperatura da bateria | sim | não | O console não a oferece por uma função documentada na libnx que usamos; a do chip aparece no lugar |
| Troféus no jogo, aviso, som e animação | sim | mesmo código | Lista carrega no console; aviso na tela ainda não visto |
| 16 idiomas e tradução do jogo | `SONIC4_LANG` e arquivos | mesmo código e chaves | Compilado; jogo visto só em inglês |
| Saves | pasta do aplicativo | `game/gamedata`, com troca segura e recuperação | Testado; criar o save causa pausa de ~3 s |
| Ida ao menu Home e volta, repouso | pausa e solta os botões | O sistema suspende tudo; os botões são soltos | Testado pelo usuário no menu Home; repouso ainda não |
| Botão Voltar | abre o menu rápido | não há | Equivalente: + e − juntos |
| Sair e voltar ao launcher | atividade | reinicia o aplicativo da tela inicial | Testado. Volta direto quando o atalho da tela inicial é o do launcher; pelo Homebrew Menu, volta a ele |
| Prioridades e núcleos por thread | políticas do Android | tabela própria para 3 núcleos | Testado |
| Aviso de carga ao sistema (ADPF) | sim | não | Não existe no console; os clocks são fixos |
| Lista de shaders pronta | gerada no uso | acompanha o jogo | Testado: sem travadas de 300 a 400 ms |

## Toque: como cada opção foi testada

Toques e botões enviados pelo PC (`switch_dev.py touch` e `key`), conferidos no que o jogo recebeu:

| Opção (`game/touch.conf`) | Resultado |
|---|---|
| `mode` auto, always, off | certo |
| `hide_on_pad` 0 e 1 | certo; o analógico só conta depois da zona morta |
| `reappear` touch, time, manual e `reappear_seconds` | certo; o toque que traz os botões não aperta nenhum |
| `shortcut` minus, l3r3, minus_r3, none | certo; `off` com `none` ainda pode ser religado com − |
| `layout` dpad e analog, `stick` fixed e floating, `dead_zone` | certo |
| Tamanho, opacidade, posição e visibilidade por botão | posição, opacidade e visibilidade certas |
| Direcional e botão ao mesmo tempo | certo |
| Dedo que desliza entre direções | certo |
| Salvar, reler sem reiniciar, restaurar o padrão | certo |
| `haptic`, `haptic_strength` | falta sentir na mão |

Durante o atalho, o jogo também recebe o botão − (Select), como em qualquer uso dele.
