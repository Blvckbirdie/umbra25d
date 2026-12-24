"""Esquemas compartilhados das tabelas de dados do Blood Song.

Fonte dos campos e valores: 02-programacao-godot.md (classes de dados,
secao 8.1) e 03-level-balance-qa.md (tabelas de numeros-base, secao 5).
Usado por validar_pacote.py e csv_para_tres.py para os dois lados nao
divergirem sobre o formato das tabelas.

Convencoes do CSV:
- UTF-8, cabecalho na primeira linha, separador ',' (aceita ';' de
  planilha pt-BR na leitura; a escrita oficial proposta e ',').
- Decimal com ponto (5.2). Com separador ';', aceita virgula decimal.
- Lista dentro de celula separada por '|' (ex.: limiares 0.65|0.35).
- id em snake_case sem acentos; nome_exibicao pode ter acentos.
- status: completo | parcial | pendente. Linha 'pendente' so precisa
  dos campos de identidade; numeros ainda nao definidos ficam vazios
  em vez de inventados.
"""

# tipo: texto | id | inteiro | decimal | booleano | lista_decimal | caminho_res
# obrigatorio: sempre | se_completo | opcional
# recomendado: vazio gera AVISO (campo sem fonte ainda, ex.: janela ativa)
ESQUEMAS = {
    "herois": {
        "arquivo": "herois.csv",
        "colunas": {
            "id": ("id", "sempre"),
            "nome_exibicao": ("texto", "sempre"),
            "cor_aura": ("texto", "sempre"),
            "status": ("texto", "sempre"),
            "jogavel_fatia_vertical": ("booleano", "sempre"),
            "hp_max": ("decimal", "se_completo"),
            "velocidade_corrida_ms": ("decimal", "se_completo"),
            "altura_pulo_m": ("decimal", "se_completo"),
            "tempo_apice_pulo_s": ("decimal", "se_completo"),
            "esquiva_distancia_m": ("decimal", "se_completo"),
            "esquiva_duracao_s": ("decimal", "se_completo"),
            "esquiva_invulneravel_s": ("decimal", "se_completo"),
            "esquiva_cooldown_s": ("decimal", "se_completo"),
            "aura_max": ("decimal", "se_completo"),
            "aura_por_golpe_basico": ("decimal", "se_completo"),
            "aura_por_golpe_direcional": ("decimal", "se_completo"),
            "aura_ao_receber_dano": ("decimal", "se_completo"),
            "aura_ao_morrer": ("decimal", "se_completo"),
            "pocao_cura_menor_hp": ("decimal", "se_completo"),
            "janela_combo_s": ("decimal", "se_completo"),
            "cena_visual": ("caminho_res", "opcional"),
            "nota": ("texto", "opcional"),
        },
    },
    "inimigos": {
        "arquivo": "inimigos.csv",
        "colunas": {
            "id": ("id", "sempre"),
            "nome_exibicao": ("texto", "sempre"),
            "estagio": ("inteiro", "sempre"),
            "arquetipo": ("texto", "sempre"),
            "fase_introducao": ("inteiro", "sempre"),
            "status": ("texto", "sempre"),
            "hp_max": ("decimal", "se_completo"),
            "velocidade_ms": ("decimal", "opcional"),  # Sapo: fonte diz so "saltos curtos"
            "alcance_percepcao_m": ("decimal", "opcional"),  # sem valor na fonte ainda
            "cooldown_ataque_s": ("decimal", "se_completo"),
            "telegrafia_s": ("decimal", "opcional"),  # minimo 0.45 quando preenchido
            "aura_recompensa": ("decimal", "se_completo"),
            "peso_pressao": ("inteiro", "se_completo"),  # Ogro conta como 2 (03, fase 7)
            "cena": ("caminho_res", "opcional"),
            "nota": ("texto", "opcional"),
        },
        "recomendadas": ["velocidade_ms", "alcance_percepcao_m", "telegrafia_s", "cena"],
    },
    "ataques": {
        "arquivo": "ataques.csv",
        "colunas": {
            "id": ("id", "sempre"),
            "dono_tipo": ("texto", "sempre"),  # heroi | inimigo | chefao
            "dono_id": ("id", "sempre"),
            "nome_exibicao": ("texto", "sempre"),
            "tipo": ("texto", "sempre"),  # neutro_1..3, cima, frente, baixo, slot_1..4, principal...
            "status": ("texto", "sempre"),
            "fase_desbloqueio": ("inteiro", "opcional"),  # so heroi
            "dano": ("decimal", "se_completo"),
            "tempo_total_s": ("decimal", "opcional"),
            "inicio_janela_ativa_s": ("decimal", "opcional"),  # sem fonte ainda
            "duracao_janela_ativa_s": ("decimal", "opcional"),  # sem fonte ainda
            "knockback_x": ("decimal", "opcional"),  # sem fonte ainda
            "knockback_y": ("decimal", "opcional"),
            "atordoamento_s": ("decimal", "opcional"),
            "custo_aura": ("decimal", "se_completo"),
            "cooldown_s": ("decimal", "se_completo"),
            "telegrafia_s": ("decimal", "opcional"),
            "pesado": ("booleano", "sempre"),
            "efeito_tipo": ("texto", "sempre"),  # nenhum|cura|veneno|lentidao|prisao|invocacao
            "efeito_valor": ("decimal", "opcional"),
            "efeito_duracao_s": ("decimal", "opcional"),
            "vfx_cena": ("caminho_res", "opcional"),
            "sfx": ("caminho_res", "opcional"),
            "nota": ("texto", "opcional"),
        },
        "recomendadas": ["inicio_janela_ativa_s", "duracao_janela_ativa_s"],
    },
    "chefoes": {
        "arquivo": "chefoes.csv",  # sem acento: 'chefões.csv' do 01 viola a regra do proprio 01
        "colunas": {
            "id": ("id", "sempre"),
            "nome_exibicao": ("texto", "sempre"),
            "fase": ("inteiro", "sempre"),
            "estagio": ("inteiro", "opcional"),
            "status": ("texto", "sempre"),
            "hp_max": ("decimal", "se_completo"),
            "limiares_fase": ("lista_decimal", "se_completo"),  # ex.: 0.65|0.35
            "fraqueza": ("texto", "opcional"),
            "invocacao_inimigo_id": ("id", "opcional"),
            "invocacao_max_simultaneos": ("inteiro", "opcional"),
            "invocacao_max_total": ("inteiro", "opcional"),
            "janela_pos_invocacao_s": ("decimal", "opcional"),
            "cena": ("caminho_res", "opcional"),
            "nota": ("texto", "opcional"),
        },
    },
    "fases": {
        "arquivo": "fases.csv",
        "colunas": {
            "numero": ("inteiro", "sempre"),
            "id": ("id", "sempre"),  # fase_001 .. fase_151
            "nome_exibicao": ("texto", "sempre"),
            "estagio": ("inteiro", "sempre"),
            "status": ("texto", "sempre"),
            "duracao_alvo_min_s": ("inteiro", "se_completo"),
            "duracao_alvo_max_s": ("inteiro", "se_completo"),
            "max_ativos": ("inteiro", "se_completo"),
            "inimigos_total_esperado": ("inteiro", "se_completo"),
            "novidade_golpe": ("texto", "opcional"),
            "novidade_inimigo_id": ("id", "opcional"),
            "chefao_id": ("id", "opcional"),
            "recompensa": ("texto", "opcional"),
            "ondas_status": ("texto", "sempre"),  # completo | parcial | pendente
            "nota": ("texto", "opcional"),
        },
    },
    "fase_ondas": {
        "arquivo": "fase_ondas.csv",
        "colunas": {
            "fase_numero": ("inteiro", "sempre"),
            "ordem": ("inteiro", "sempre"),
            "arena": ("texto", "sempre"),
            "inimigo_id": ("id", "sempre"),
            "quantidade": ("inteiro", "sempre"),
            "ponto_spawn": ("texto", "opcional"),  # definido na cena, nao na fonte
            "hp_override": ("decimal", "opcional"),  # ex.: Lobo tutorial fase 1 = 24
            "nota": ("texto", "opcional"),
        },
    },
}

# Decisoes travadas verificaveis (contexto do projeto + 02 secao 1 + 03 secao 1)
HEROIS_TRAVADOS = {
    "libras": "vermelha",
    "principe": "azul",
    "morgana": "roxa",
    "elfa": "verde",
    "anao_guerreiro": "amarela",
}
TOTAL_FASES = 151
TOTAL_CHEFOES = 16
TOTAL_INIMIGOS_COMUNS = 35
INIMIGOS_POR_ESTAGIO = 7
FASE_LUCIFER = 151
LIMIAR_LUCIFER = 0.5
ARQUETIPOS = {"melee", "ranged", "fast", "tank", "controller", "explosive", "support"}
TELEGRAFIA_MINIMA_S = 0.45       # 03, principio 5
TELEGRAFIA_PESADA_MINIMA_S = 0.75
MAX_ATIVOS_TETO = 5              # 03, principio 4 (tabela da fatia usa no maximo 4)
MAX_CONTROLE_SUPORTE_SIMULTANEOS = 2
