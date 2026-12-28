# Identificação e dispositivo ativo

## Que controle é

`glyph_set_for_device(vid, pid, tipo)` decide nesta ordem:

1. **Fabricante e produto (VID/PID)** numa tabela de 470 aparelhos, gerada da lista de controles do SDL 2.32.8.
2. **Tipo informado pelo SDL**, quando o aparelho não está na tabela.
3. **Só o fabricante**: Microsoft vira Xbox genérico, Sony vira PlayStation genérico, Nintendo vira Switch e
   Valve vira letras.
4. **Controle genérico**.

O nome comercial nunca é usado.

| Plataforma | De onde vêm os identificadores |
|---|---|
| Linux, Android | SDL2 |
| Windows | `XInputGetCapabilitiesEx`. Sem resposta, usa Xbox genérico |
| Nintendo Switch | tipo de controle informado pelo console (libnx) |

**Limite do Windows:** o jogo lê controles só por XInput. Um controle PlayStation ou Nintendo precisa de um
programa como o Steam Input, que o apresenta como Xbox; os ícones serão de Xbox. Nesse caso, escolha o estilo à mão.

## Quem está em uso

Fontes possíveis: controles, tela de toque e teclado. As regras ficam em `glyph_input`
(`runtime/common/glyphs/glyphs.c`):

- Só **uso real** troca de fonte: um botão novo apertado, ou um analógico que sai do centro (metade do curso).
- Outra fonte só assume quando a atual está quieta há **400 ms**. Quem segura o analógico e toca na tela não vê
  os ícones piscarem.
- Um botão ou analógico parado na mesma posição por **5 s** deixa de contar como uso. Assim, um controle com
  defeito não prende os ícones.
- Se o controle em uso é desconectado, assume outro conectado ou, sem nenhum, o toque (Android) ou o teclado (PC).

O controle em uso também passa a **comandar o jogo**, que só lê a primeira porta. As duas portas trocam de lugar
em `cellPad.c` (`pad_host`). No Switch, essa escolha continua com o sistema de controles próprio do console.

## Custo

A verificação usa o estado que o jogo já leu; não há leitura extra. O arquivo de preferências é consultado a cada
500 ms. No Android, o SDL procura controles novos a cada 3 s, então um botão apertado logo após conectar pode não contar.
