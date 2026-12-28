# Controle do Switch pelo PC

O equivalente ao ADB neste projeto: `sonic4-dev.nro` no console e `scripts/switch_dev.py` no PC, pela rede local.
Não há módulo de sistema, nem mudança de configuração do console.

## Como funciona
1. O atalho **Sonic 4 Dev** abre o agente, que espera comandos na porta 28290.
2. `run` pede ao carregador que abra outro NRO com `--dev`.
3. Um programa aberto assim mantém o mesmo serviço numa thread própria (log, captura de tela, teclas, parada).
4. Ao terminar ou falhar, ele chama `appletRestartProgram`. O aplicativo reinicia e o agente volta.

| Comando | Efeito |
|---|---|
| `find`, `info` | endereço; firmware, memória, clocks, bateria, temperatura |
| `put`, `get`, `ls` | arquivos, com CRC-32 no envio |
| `run`, `stop` | abre um NRO; encerra o teste |
| `log -f` | log ao vivo |
| `shot`, `video N` | captura de tela; sequência de capturas em MP4 |
| `key` | botões e direcional |
| `test NRO` | envia, abre, acompanha, espera o fim e guarda tudo em `build/switch/runs/` |

## Limites de segurança
- Só alcança `switch/sonic4-probe`. Não existe comando para apagar.
- Ao substituir um arquivo, o anterior fica como `.prev`. `sonic4-probe.nro`, `report.txt` e `dev.token` são recusados.
- Cada comando leva uma senha gerada no PC (`build/switch/dev.token`, fora do git). Ela passa sem criptografia: use só em rede doméstica.

## O que não faz
- Não age fora do nosso aplicativo (menu HOME, Sphaira, outros jogos).
- Se o console mostrar a tela de erro do Atmosphère, é preciso abrir o atalho de novo.
- Não é depurador. O Atmosphère tem um servidor GDB, mas ligá-lo exige alterar `system_settings.ini` e reiniciar.

## Situação
Protocolo testado no PC (39 verificações em `runtime/switch/dev/tests/test_devlink.py`). No console: envio (1,2 MB/s), abertura, log ao vivo, captura e volta automática após falha e após fim normal. Vídeo e teclas ainda não testados lá.
