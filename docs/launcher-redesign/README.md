# Redesign dos launchers (PC e Android)

Uma única interface em Rust (`launcher/src/ui`) atende Windows, Linux e Android. O que muda
entre eles é a disposição: barra superior em janelas largas, barra inferior no celular.

## Navegação

| Área | Conteúdo |
|---|---|
| Jogar | Logo, botão de jogar, resumo do save, painel Online, Discord |
| Online | Visão geral, Progresso, Conquistas, Avaliações, Comentários, Novidades, Relatórios, Conta |
| Conquistas | Resumo, filtros, lista |
| Configurações | Jogo, Gráficos, Áudio e Controle, Overlay, Geral, Atualizações, Avançado, Sobre |

Conta e notificações ficam no canto superior em todas as páginas.

## Opções

- **À vista:** predefinições, resolução, modo de exibição, VSync, limite de FPS, proporção,
  ultrawide, anti-aliasing, filtro anisotrópico, áudio, mudo, botão de confirmação, idioma.
- **Em "Avançado":** demais opções do renderizador, buffer e downmix de áudio, dados do controle,
  hashes e caminhos, RetroAchievements, diagnóstico e logs.
- **Removida:** só a chave do ZCULL, que estava sempre desabilitada. O botão Salvar dos gráficos
  deu lugar ao salvamento automático.

## Sugestões (`ui/suggestions.rs`)

Uma por vez, no máximo uma por dia e duas vezes cada; nunca na primeira abertura, nos primeiros
20 segundos ou com o jogo aberto. A dispensada não volta. Estado em `Config/suggestions.json`;
podem ser desligadas em Configurações > Geral. O convite do Discord usa `DISCORD_INVITE_URL`.

## Logo

Original em `launcher/assets/branding/sonic4-logo.png`. Emblemas e ícones de PC e Android saem
dele com `scripts/gen_branding.py`.

## Servidor Online

O endereço oficial entra na compilação pela variável `SONIC4_ONLINE_API`. Sem ela, o launcher
avisa que o Online não está disponível naquela versão.

## Capturas

Em `screenshots/`: PC (Linux, em janela de teste) e Moto G42, contra um servidor local com contas
de teste. `android-sem-servidor` e `android-inicio` são anteriores aos últimos ajustes de título.

## Vídeo da Splash Hill

O fundo da tela Jogar e a prévia do overlay mostram uma corrida pela Splash Hill Zone Ato 1,
gravada no próprio jogo e sem o placar (`launcher/assets/splash_hill.m1v`, 1280×512, 30 fps,
6,5 s em laço, sem som; no Android, `splash_hill_mobile.m1v`, 800×320, mais leve de decodificar). `scripts/gen_stage_video.py` explica a gravação e gera o arquivo.

O vídeo é MPEG-1, decodificado por `launcher/native/pl_mpeg.h` numa thread própria
(`launcher/src/ui/stage_video.rs`). A decodificação para quando o vídeo não está na tela ou a
janela está minimizada. Antes de o jogo abrir, a thread é encerrada e o quadro fica parado.
