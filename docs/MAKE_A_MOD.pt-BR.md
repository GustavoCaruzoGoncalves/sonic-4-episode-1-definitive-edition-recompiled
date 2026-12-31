# Como fazer um mod, passo a passo

[English](MAKE_A_MOD.md)

Você não precisa saber programar. Esta página faz três mods pequenos, do mais fácil para o mais difícil:

1. [Sonic de outra cor](#1-sonic-de-outra-cor) (uma imagem)
2. [Sua música na primeira fase](#2-sua-música-na-primeira-fase) (um som)
3. [Um movimento novo para o Sonic](#3-um-movimento-novo-para-o-sonic) (algumas linhas de código para copiar)

Um mod é uma pasta só com os arquivos que você muda. O jogo em si nunca é alterado: desligue o mod e tudo volta a ser como antes.

Use um computador (Windows ou Linux) para criar. O mod pronto funciona no Windows, Linux, Android e Nintendo Switch.

## Antes de começar

1. Abra o launcher e vá em *Configurações > Mods*.
2. Ligue **Eu crio mods**. Aparecem botões novos.
3. Aperte **Extrair os arquivos do jogo** e espere a mensagem no rodapé: leva alguns minutos e ocupa cerca de 600 MB. Eles vão para a pasta `Game files`, ao lado da pasta
   `Mods`. É de lá que você pega os originais. Eles pertencem à SEGA: use como base, mas não passe para outras pessoas.

## 1. Sonic de outra cor

Você precisa de um editor de imagens que abra arquivos `.DDS`, como o [GIMP](https://www.gimp.org) (gratuito).

1. Aperte **Criar um mod**. A pasta do mod novo, `My mod`, se abre.
2. Apague `script.lua` e `sdk.ini`: um mod só de imagens não precisa deles.
3. Abra `mod.ini` em um editor de texto e escreva um nome para o mod e o seu:

   ```ini
   Name=Sonic Verde
   Authors=Eu
   Version=1.0
   ```

4. Na pasta do mod, crie a pasta `G_COM`, dentro dela `PLY`, e dentro dessa `SON_TEX.AMB`. Sim, uma pasta com ponto no nome. O caminho tem que ser igual ao de `Game files`:

   ```
   My mod/
     mod.ini
     G_COM/
       PLY/
         SON_TEX.AMB/
           CHR_SONIC_BODY01_DIF.PNG      <- você cria este no próximo passo
   ```

5. No GIMP, abra `Game files/G_COM/PLY/SON_TEX.AMB/CHR_SONIC_BODY01_DIF.DDS`. É a pele do Sonic. Mude a cor em *Cores > Matiz-Saturação*, ou pinte por cima.
6. Exporte (*Arquivo > Exportar como*) com o nome `CHR_SONIC_BODY01_DIF.PNG` para a pasta do passo 4. O nome tem que ser o mesmo; só o final muda.
7. No launcher, ligue o mod e aperte **Verificar**. Deve aparecer *Nada de errado foi encontrado*.
8. Abra o jogo. O Sonic está verde. A bola em que ele se transforma no chão é outra imagem, `CHR_SONIC_SPIN_DEF`, e continua azul: faça o mesmo com ela.

Para mudar outra coisa, faça o mesmo com outro arquivo. Na mesma pasta:

| Arquivo | O que é |
| --- | --- |
| `CHR_SONIC_BODY01_DIF` | pele do Sonic |
| `CHR_SONIC_SHOES_DIF` | tênis |
| `CHR_SONIC_CLOTH_DIF` | luvas, meias e a sola dos tênis |
| `CHR_SONIC_EYE_DIF_L`, `CHR_SONIC_EYE_DIF_R` | olhos |
| `CHR_SONIC_SPIN_DEF` | a bola em que ele se transforma |

Procure o resto em `Game files`: `G_ZONE1` a `G_ZONE4` são as zonas e `DEMO` tem os menus.

## 2. Sua música na primeira fase

O jogo toca arquivos `.adx`. O [FFmpeg](https://ffmpeg.org) (gratuito) cria esses arquivos a partir de um MP3 ou WAV.

1. Aperte **Criar um mod**, apague `script.lua` e `sdk.ini` e preencha `mod.ini`, como antes.
2. Na pasta do mod, crie este caminho. Como antes, cada parte é uma pasta:

   ```
   SOUND/SONICDL_SNG01/Synth/materials/S4EP1_00_Z1A1_Normal_Mixed4816_wav.aax
   ```

3. Cada música tem dois arquivos: `Intro.adx` toca uma vez e `Loop.adx` se repete depois dele. Ponha sua música na pasta do passo 2, abra um terminal ali e rode estas duas linhas. A primeira faz da
   sua música a parte que se repete; a segunda cria um começo em silêncio, bem curto:

   ```bash
   ffmpeg -i musica.mp3 -ar 48000 -ac 2 -map 0:a -c:a adpcm_adx Loop.adx
   ffmpeg -f lavfi -i anullsrc=r=48000:cl=stereo -t 0.1 -c:a adpcm_adx Intro.adx
   ```

4. Apague `musica.mp3` da pasta do mod, ligue o mod, aperte **Verificar** e jogue a primeira fase.

As outras músicas estão em `Game files/SOUND/SONICDL_SNG01/Synth/materials`. `Z1A1` é zona 1, ato 1. Cada ato também tem uma música `Speedup`, para quando o Sonic está com os tênis de velocidade; troque
essa também, senão toca a original.

## 3. Um movimento novo para o Sonic

Este dá anéis ao Sonic no começo e deixa ele cair devagar enquanto você segura para cima. Também mostra como criar opções que o jogador muda no launcher.

1. Aperte **Criar um mod** e preencha `mod.ini`. Desta vez, fique com os outros dois arquivos.
2. Abra `sdk.ini`, apague tudo e cole isto. Cada `[option ...]` é uma opção que o launcher mostra embaixo do mod:

   ```ini
   id = seunome.planar
   sdk = 1

   [option rings]
   name = Anéis no começo
   range = 0 to 100 step 5
   default = 50

   [option glide]
   name = Segurar para cima no ar para cair devagar
   default = true
   ```

3. Abra `script.lua`, apague tudo e cole isto. As linhas que começam com `--` são anotações para você:

   ```lua
   -- O Sonic acabou de entrar em uma fase.
   game.on("player", function(player)
       player.rings = mod.options.rings
       print("comecou com", player.rings, "aneis")
   end)

   -- 60 vezes por segundo, antes de o jogo mover o Sonic.
   game.on("player_step", function(player)
       if mod.options.glide and not player.on_ground and pad.is_held(pad.up) then
           player.speed_y = math.min(player.speed_y, 1)
       end
   end)
   ```

4. Ligue o mod, aperte **Verificar** e jogue. Pule e segure para cima.
5. Volte ao launcher. Embaixo do mod aparece o que o `print` escreveu e os erros do script, se houver, com o número da linha.

Agora mude um número e abra o jogo de novo: `1` é a velocidade da queda. Tudo o que um script pode fazer está em [MOD_SDK.md](MOD_SDK.md) (em inglês).

## Passe para outras pessoas

1. Aperte **Empacotar em ZIP**. O arquivo fica na pasta `Mods packed`, ao lado de `Mods`.
2. Quem recebe aperta **Instalar um mod** no launcher e escolhe o ZIP. É assim também que você leva o mod para o celular ou o Switch: copie o ZIP para lá e instale.
3. Você pode publicar no [GameBanana](https://gamebanana.com). Se tiver script ou opções, avise que precisa do Sonic 4 Recompiled: a versão de PC do jogo só lê as imagens, os sons e os modelos.

Não coloque no mod arquivos do jogo que você não mudou.

## Se não funcionar

| O que acontece | O que fazer |
| --- | --- |
| **Verificar** diz *nothing in it is used* (nada é usado) | Os nomes das pastas não são os de `Game files`. Compare um por um. |
| Nada mudou no jogo | O mod está ligado? Você abriu o jogo de novo? As mudanças só valem quando o jogo abre. |
| O launcher diz que um arquivo ficou de fora por não existir nesta versão | O nome de uma pasta ou arquivo está errado. Compare com o caminho em `Game files`. |
| O launcher diz que um arquivo está danificado ou em outro formato | A imagem ou o som foi salvo em outro formato. Exporte de novo como PNG, ou como ADX com as linhas acima. |
| Outro mod ganha do seu | Quando dois mods mudam o mesmo arquivo, vale o que está mais acima na lista. Aperte **Mover para Cima**. |
| Uma linha com `error` embaixo do mod | Um erro no script. O número é o da linha em `script.lua`. |
| O jogo fecha ao abrir | Desligue o mod, abra o jogo e vá devolvendo suas mudanças uma de cada vez. |

Ainda sem solução? Pergunte no [Discord](https://discord.gg/qnPu3VTdqx) do projeto.

## Para ir além

- [MODS.md](MODS.md) (em inglês): todos os formatos de arquivo que podem ser usados.
- [MOD_SDK.md](MOD_SDK.md) (em inglês): opções, dependências, patches e tudo para scripts.
