# Relatório final

O launcher identifica o hardware, joga um trecho real da primeira fase e escolhe a melhor imagem que mantém 60 FPS. Funciona de ponta a ponta no Linux e nos dois Motorola. No Windows, o jogo e o launcher compilam, mas falta testar em Windows nativo.

## Resultado

| Aparelho | Antes | Automático | FPS | 1% low | Atrasados em 60 s |
|---|---|---|---|---|---|
| Moto G52 | 58,9 FPS, 200 atrasados | 660p | 59,9 | 38,7 | 68 |
| Moto G9 Play | 56,9 FPS, 463 atrasados | 600p | 59,7 | 33,7 | 110 |
| PC com RTX 5060 | 59,5 FPS a 1080p sem filtros | 1440p, MSAA 4×, AF 16× | 59,8 | 49,0 | 7 |

- **O G52 não precisa de Full HD.** Em 1080p faz 42,9 FPS. Em 720p faz 59,3 a 59,7, no limite do aparelho; 660p tem folga.
- **O ritmo se mantém:** 19 minutos seguidos em cada celular, sem queda (59,6 a 59,9 no G52; 59,5 a 59,7 no G9 Play).
- **Mesma GPU, escolhas diferentes.** Os dois celulares têm a Adreno 610 e receberam resoluções diferentes, porque a escolha vem da medição.
- **Nos celulares restam de 2 a 3% de quadros atrasados que não vêm da resolução.** O gargalo ali é a CPU; baixar para 540p não os elimina. O launcher diz isso na tela.

## O que foi verificado

| Item | Linux | Windows | Moto G52 | Moto G9 Play |
|---|---|---|---|---|
| Detecção na tela | sim | compila | sim | sim |
| Benchmark completa o ato | sim | sim, no Wine | sim | sim |
| Busca pelo launcher | três modos | não | três modos | Automático |
| Resolução dinâmica em jogo | sim | teste automático | sim | sim |
| Partida pelo Jogar entra no histórico | sim | não | sim | sim |
| Mudança à mão e "Voltar ao automático" | sim | mesmo código | mesmo código | mesmo código |
| Economia de energia | não se aplica | não se aplica | não | sim |
| Sessão de 19 minutos | não | não | sim | sim |

Testes automáticos: 123 do launcher; controle de resolução; troca de resolução em 7 configurações por renderizador (Android, Linux, Windows) sem erros de validação do Vulkan; opções gráficas 16/16 no Android e no Linux e 14/16 no Windows. As duas falhas do Windows são do próprio teste, que roda aquele código no Linux e conta threads de shader de outro jeito.

O launcher do Switch continua compilando, sem nada disto dentro.

## O que falta

1. **Windows nativo com a RTX 5060:** detecção, benchmark e busca.
2. **PC em tela cheia no monitor real:** as medições usaram uma tela virtual com janela pequena.
3. **Outras fases:** o benchmark cobre só a Splash Hill 1. Fases mais pesadas dependem da folga e da resolução dinâmica.
4. **Celular muito quente:** nenhum aparelho chegou ao aviso "severo" do Android.
5. **Computador com duas GPUs:** a escolha manual existe, mas não havia onde testar.
6. **Duas ou mais rodadas por resolução:** as tabelas fixas têm uma rodada cada. Rodadas repetidas variaram até uns 0,4 FPS e 1,5% de atrasos.

## Decisões para quem mantém o projeto

- Instalação nova começa em Automático; quem atualiza continua em Manual.
- Até a primeira medição, o Automático joga com resolução dinâmica a partir de 720p.
- Os limites de cada modo (GPU e atrasos) estão em `launcher/src/auto_graphics.rs` e foram ajustados com estes dois celulares.

Nenhum commit foi feito. Física, velocidade do jogo e o alvo do Switch não mudaram.
