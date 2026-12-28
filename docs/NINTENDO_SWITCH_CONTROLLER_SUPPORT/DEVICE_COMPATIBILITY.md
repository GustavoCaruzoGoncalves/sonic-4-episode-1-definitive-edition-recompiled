# Compatibilidade de dispositivos

Situação em 27/12/2026. "Virtual" é um controle criado pelo serviço de testes do próprio console (`hiddbg`): passa pelo mesmo caminho de leitura, mas **não é um controle físico**.

| Dispositivo | Implementado | Compila | Virtual no console | Físico |
|---|---|---|---|---|
| Joy-Con encaixados (portátil) | Sim | Sim | Só detecção do real | **Pendente** nesta versão |
| Joy-Con esquerdo sozinho | Sim | Sim | Aprovado | **Pendente** |
| Joy-Con direito sozinho | Sim | Sim | Aprovado | **Pendente** |
| Par de Joy-Con | Sim | Sim | Aprovado | **Pendente** |
| Pro Controller | Sim | Sim | Aprovado | **Pendente** |
| Outros que o console apresenta como Pro (USB ou Bluetooth) | Sim, mesmo caminho do Pro | Sim | Não testado | Não testado |
| GameCube, NES, SNES, N64, Mega Drive (Switch Online) | Leitura básica, como "Outro controle" | Sim | Não testado | Não testado |

O tipo vem do estilo e das partes informadas pelo console, nunca do nome. Um controle que o console não reconhece sozinho não chega ao jogo; nenhum módulo de sistema foi instalado para contornar isso.

Limites conhecidos:
- Um controle de outra marca apresentado como Pro aparece com o nome e o desenho do Pro e usa a configuração dele.
- Sensores de movimento não são usados. O jogo pede o recurso, mas o runtime não entrega esses dados em nenhuma plataforma.
- O serviço de testes descarta SL e SR. Nos testes virtuais, esses dois botões foram somados na leitura; só o teste físico confirma o caminho deles.
