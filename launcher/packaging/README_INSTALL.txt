SONIC 4 RECOMP — ALPHA 1 (v0.1.0-alpha.1) — WINDOWS x86-64 (PORTATIL)
=====================================================================

ESTA E UMA VERSAO ALPHA. Espere bugs, travamentos e recursos incompletos.
Projeto de fas, sem afiliacao com SEGA, Sony ou Sonic Team.

REQUISITOS
----------
- Windows 10 ou 11, 64-bit.
- GPU com OpenGL 3.3 ou driver Vulkan atualizado (NVIDIA, AMD ou Intel).
  O OpenGL precisa de Runtime\spirv-cross-c-shared.dll ao lado do executavel do jogo.
- Microsoft Visual C++ Redistributable 2015-2022 (x64):
  https://aka.ms/vs/17/release/vc_redist.x64.exe
  (o launcher avisa se estiver faltando).
- Sua propria copia legal de Sonic the Hedgehog 4: Episode I — EU (NPEB00153):
  o .PKG e a licenca .RAP (EP0177-NPEB00153_00-SONICDL000000000.rap).
- Seu proprio arquivo de chaves do PS3 (formato "keys" do scetool com as secoes
  usadas por PKG/RAP/NPDRM). Este projeto NAO distribui chaves. Veja docs/KEYS.md
  no repositorio.

COMO USAR
---------
1. Extraia este ZIP em qualquer pasta (ex.: C:\Games\Sonic4Recomp).
2. Abra Sonic4RecompLauncher.exe e inicie o assistente de importacao.
3. Selecione o seu arquivo de chaves.
4. Escolha uma das opcoes:
   A) Arquivo .ZIP contendo o .PKG e o .RAP (subpastas sao aceitas).
   B) .PKG e .RAP selecionados separadamente.
5. Confirme o resumo e aguarde a preparacao (validacao, extracao e decriptacao
   do EBOOT, tudo local).
6. Clique em Jogar.

CONTROLES
---------
- Controle XInput (Xbox ou compativel): mapeado automaticamente.
- Teclado (somente com a janela do jogo em foco; pode ser desligado no launcher):
    Setas = direcional      Z = X (Cross)       X = Bola (Circle)
    A = Quadrado            S = Triangulo       Enter = Start
    Tab = Select            Q / W = L1 / R1     1 / 2 = L2 / R2

DADOS, SAVES E LOGS
-------------------
- Tudo fica em %LOCALAPPDATA%\Sonic4Recomp (configuracoes, jogo preparado,
  saves, cache Vulkan e logs).
- O pacote de diagnostico exportado pelo launcher nunca inclui .RAP nem chaves.

PROBLEMAS CONHECIDOS
--------------------
- Apenas a edicao EU (NPEB00153) e suportada.
- Recursos online (Leaderboards/PSN) nao funcionam: o jogo cancela a conexao e
  volta ao menu.
- Opcoes graficas marcadas como experimentais podem nao ter efeito. Os valores
  padrao sao a configuracao testada.
- Cada reimportacao guarda a versao anterior em %LOCALAPPDATA%\Sonic4Recomp\Backups;
  apague as pastas antigas manualmente se precisar de espaco.
- Alguns icones do launcher aparecem como quadrados vazios (cosmetico).
- "AUDIO_KEY=FAIL" no log: feche o jogo pelo launcher e abra novamente.

Este pacote NAO contem arquivos do jogo, assets, .PKG, .RAP nem chaves.
