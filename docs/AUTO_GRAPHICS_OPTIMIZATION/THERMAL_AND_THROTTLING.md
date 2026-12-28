# Temperatura e desempenho sustentado

| Sinal | Efeito |
|---|---|
| Android: estado térmico "severo" ou pior | desce um nível, e outro a cada 30 s enquanto durar; a subida fica proibida |
| Android: "moderado", ou folga térmica quase no fim | não sobe |
| Economia de energia | não sobe |
| Temperatura normal por 2 minutos | devolve um nível de cada vez |
| Clock reduzido pelo sistema | aparece como GPU mais lenta e quadros perdidos, e a resolução desce |

A temperatura vem da API pública `AThermal` do Android. Não há root, overclock ou mudança de kernel.

## Limites

- Nos dois Motorola, a API existe, mas a folga térmica não devolve valor. Só o estado está disponível.
- O estado continuou em 0 ("nenhum") com a bateria a 44 °C: o aviso do sistema chega tarde. O que protege na prática é a medição dos quadros.
- Clock de CPU e GPU não entra na decisão, porque o da GPU não é legível.
- No PC, a temperatura não é usada; vale a medição dos quadros.
- Fica sem teste real o nível "severo": nenhum aparelho chegou a ele. A regra foi conferida em teste automático.
