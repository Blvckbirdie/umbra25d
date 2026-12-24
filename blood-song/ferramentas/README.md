# Ferramentas de produção

Especificação completa: `../docs/umbra25d/03-pipeline-dados-umbra25d.md`.
Requisitos: Python 3.10+, só biblioteca padrão.

| Ferramenta | O que faz |
|---|---|
| `csv_para_umbra.py` | Valida os CSV e gera JSON determinístico de tuning/dados para o Umbra25D. Substitui o antigo `csv_para_tres.py` (Godot, fora deste repo). |
| `validar_pacote.py` | Validador das tabelas (usado pelo conversor). |
| `esquemas.py` | Esquemas/tipos das 6 tabelas CSV canônicas. |
| `exemplos/ok/` | CSV de exemplo válidos (mesmos de `../dados/`). |
| `exemplos/quebrado/` | CSV com erros plantados, para testar o validador (8 erros detectados neste layout; o 9º era um arquivo duplicado `chefões.csv`, fora do repo). |
| `exemplos-saida-ok/` | Saída real gerada dos exemplos ok (5 JSON + manifesto `.geracao.json`). |

```bash
# exemplo ok: exit 0, 5 JSON gerados
python3 ferramentas/csv_para_umbra.py dados /tmp/bs-umbra
# exemplo quebrado: exit 1, 8 erros detectados, nada é escrito
python3 ferramentas/csv_para_umbra.py ferramentas/exemplos/quebrado /tmp/bs-umbra
```

Não editar JSON gerado à mão: o manifesto `.geracao.json` detecta e recusa
sobrescrever sem `--forcar` — ajuste sempre no CSV. `.uscene` ainda não é
gerada: sintaxe a confirmar no repo do motor.
