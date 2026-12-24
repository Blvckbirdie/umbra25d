#!/usr/bin/env python3
"""Validador de pacote/consistencia do Blood Song (prototipo, so stdlib).

Uso:
  python3 validar_pacote.py <raiz> [--modo dados|pacote|projeto]
                            [--escopo fatia-vertical|completo]
                            [--estrito] [--json]

  <raiz>          pasta que contem dados/ (modo dados) ou a raiz do
                  pacote/projeto (modos pacote/projeto). Se a propria
                  pasta passada for a de dados, tambem funciona.
  --modo dados    so nomenclatura + tabelas CSV (padrao).
  --modo pacote   + arquivos obrigatorios do pacote (estrutura do
                  01-coordenacao-antigravity.md, secao 2).
  --modo projeto  + arquivos obrigatorios do projeto Godot
                  (02-programacao-godot.md, secao 2) e existencia das
                  cenas referenciadas nos CSV.
  --escopo        fatia-vertical (padrao): fases 1-10, 7 inimigos do
                  Estagio 1, Guardiao na fase 10, Libras completo.
                  completo: 151 fases, 16 chefoes, 35 inimigos, 5 herois.
  --estrito       avisos tambem reprovam (exit 1).

Saida: relatorio texto (ou JSON com --json). Exit 0 = ok,
1 = erros (ou avisos com --estrito), 2 = uso incorreto.
Cada achado: [ERRO|AVISO] CODIGO arquivo:linha coluna - mensagem.
"""
import argparse
import csv
import json
import re
import sys
import unicodedata
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from esquemas import (  # noqa: E402
    ARQUETIPOS, ESQUEMAS, FASE_LUCIFER, HEROIS_TRAVADOS,
    INIMIGOS_POR_ESTAGIO, LIMIAR_LUCIFER, MAX_ATIVOS_TETO,
    MAX_CONTROLE_SUPORTE_SIMULTANEOS, TELEGRAFIA_MINIMA_S,
    TELEGRAFIA_PESADA_MINIMA_S, TOTAL_CHEFOES, TOTAL_FASES,
    TOTAL_INIMIGOS_COMUNS,
)

RE_SNAKE = re.compile(r"^[a-z0-9]+(_[a-z0-9]+)*$")
RE_ARQUIVO = re.compile(r"^[a-z0-9]+(_[a-z0-9]+)*(\.[a-z0-9]+)?$")
RE_DOC_NUMERADO = re.compile(r"^\d{2}-[a-z0-9]+(-[a-z0-9]+)*\.md$")
PERMITIDOS = {"README.md", "project.godot", "export_presets.cfg", ".gitignore"}
IGNORAR_DIRS = {".git", ".godot", "__pycache__", "node_modules"}

OBRIGATORIOS = {
    "pacote": [
        "README.md", "docs/00-decisoes-travadas.md", "docs/01-coordenacao.md",
        "dados/herois.csv", "dados/inimigos.csv", "dados/chefoes.csv",
        "dados/fases.csv", "dados/ataques.csv", "dados/fase_ondas.csv",
    ],
    "projeto": [
        "project.godot", "README.md", "export_presets.cfg",
        "src/data/hero_data.gd", "src/data/enemy_data.gd",
        "src/data/boss_data.gd", "src/data/attack_data.gd",
        "src/data/level_data.gd", "scenes/main.tscn", "tools/README.md",
    ],
}


class Relatorio:
    def __init__(self):
        self.achados = []

    def erro(self, codigo, arquivo, mensagem, linha=None, coluna=None):
        self.achados.append(self._item("ERRO", codigo, arquivo, mensagem, linha, coluna))

    def aviso(self, codigo, arquivo, mensagem, linha=None, coluna=None):
        self.achados.append(self._item("AVISO", codigo, arquivo, mensagem, linha, coluna))

    @staticmethod
    def _item(nivel, codigo, arquivo, mensagem, linha, coluna):
        return {"nivel": nivel, "codigo": codigo, "arquivo": str(arquivo),
                "linha": linha, "coluna": coluna, "mensagem": mensagem}

    @property
    def erros(self):
        return [a for a in self.achados if a["nivel"] == "ERRO"]

    @property
    def avisos(self):
        return [a for a in self.achados if a["nivel"] == "AVISO"]


def sugestao_snake(nome):
    sem_acento = unicodedata.normalize("NFKD", nome).encode("ascii", "ignore").decode()
    return re.sub(r"[^a-z0-9._-]+", "_", sem_acento.lower()).strip("_")


def validar_nomenclatura(raiz, rel):
    for caminho in sorted(raiz.rglob("*")):
        if any(p in IGNORAR_DIRS for p in caminho.relative_to(raiz).parts):
            continue
        nome = caminho.name
        if nome in PERMITIDOS or RE_DOC_NUMERADO.match(nome):
            continue
        if RE_ARQUIVO.match(nome):
            continue
        rel.erro("NOM-01", caminho.relative_to(raiz),
                 f"nome fora de snake_case sem acentos: '{nome}' "
                 f"(sugestao: '{sugestao_snake(nome)}')")


def ler_csv(caminho, rel):
    """Retorna (linhas, cabecalho). Aceita ',' ou ';' (planilha pt-BR)."""
    texto = caminho.read_text(encoding="utf-8-sig")
    primeira = texto.splitlines()[0] if texto.strip() else ""
    delimitador = ";" if primeira.count(";") > primeira.count(",") else ","
    leitor = csv.DictReader(texto.splitlines(), delimiter=delimitador)
    linhas = []
    for i, bruta in enumerate(leitor, start=2):
        linha = {}
        for chave, valor in bruta.items():
            if chave is None:
                rel.erro("CSV-03", caminho.name, "celulas a mais que o cabecalho", i)
                continue
            v = (valor or "").strip()
            if delimitador == ";" and re.fullmatch(r"-?\d+,\d+", v):
                v = v.replace(",", ".")
            linha[chave.strip()] = v
        linha["_linha"] = i
        linhas.append(linha)
    return linhas, [c.strip() for c in (leitor.fieldnames or [])]


def converter(valor, tipo):
    if valor == "":
        return None
    if tipo in ("texto", "id", "caminho_res"):
        return valor
    if tipo == "inteiro":
        return int(valor)
    if tipo == "decimal":
        return float(valor)
    if tipo == "booleano":
        if valor.lower() in ("true", "1", "sim"):
            return True
        if valor.lower() in ("false", "0", "nao"):
            return False
        raise ValueError(valor)
    if tipo == "lista_decimal":
        return [float(p) for p in valor.split("|") if p.strip()]
    raise ValueError(tipo)


def carregar_tabelas(dir_dados, rel):
    tabelas = {}
    for nome, esquema in ESQUEMAS.items():
        caminho = dir_dados / esquema["arquivo"]
        if not caminho.exists():
            nivel = rel.aviso if nome == "fase_ondas" else rel.erro
            nivel("PAC-02", caminho, "tabela obrigatoria ausente")
            tabelas[nome] = []
            continue
        linhas, cabecalho = ler_csv(caminho, rel)
        esperadas = list(esquema["colunas"])
        for col in esperadas:
            if col not in cabecalho:
                rel.erro("CSV-01", caminho.name, f"coluna obrigatoria ausente: {col}")
        for col in cabecalho:
            if col not in esperadas:
                rel.aviso("CSV-02", caminho.name,
                          f"coluna desconhecida (fora do esquema): {col}")
        vazios_recomendados = {}
        for linha in linhas:
            status = linha.get("status", "completo")
            for col, (tipo, obrig) in esquema["colunas"].items():
                bruto = linha.get(col, "")
                if bruto == "":
                    if obrig == "sempre" or (obrig == "se_completo" and status == "completo"):
                        rel.erro("CSV-04", caminho.name,
                                 "campo obrigatorio vazio", linha["_linha"], col)
                    elif col in esquema.get("recomendadas", []) and status == "completo":
                        vazios_recomendados.setdefault(col, []).append(linha["_linha"])
                    linha[col] = None
                    continue
                try:
                    linha[col] = converter(bruto, tipo)
                except ValueError:
                    rel.erro("CSV-06", caminho.name,
                             f"valor invalido para tipo {tipo}: '{bruto}'",
                             linha["_linha"], col)
                    linha[col] = None
                if tipo == "id" and bruto and not RE_SNAKE.match(bruto):
                    rel.erro("NOM-02", caminho.name,
                             f"id fora de snake_case sem acentos: '{bruto}'",
                             linha["_linha"], col)
                if tipo == "caminho_res" and bruto and not bruto.startswith("res://"):
                    rel.erro("REF-05", caminho.name,
                             f"caminho deve comecar com res://: '{bruto}'",
                             linha["_linha"], col)
            if "status" in esquema["colunas"] and status not in ("completo", "parcial", "pendente"):
                rel.erro("CSV-07", caminho.name,
                         f"status invalido: '{status}' (completo|parcial|pendente)",
                         linha["_linha"], "status")
        for col, linhas_vazias in vazios_recomendados.items():
            rel.aviso("CSV-05", caminho.name,
                      f"campo recomendado vazio em {len(linhas_vazias)} linha(s) "
                      f"completa(s) (linhas {linhas_vazias[0]}-{linhas_vazias[-1]}; "
                      f"sem valor na fonte ainda?)", None, col)
        tabelas[nome] = linhas
    return tabelas


def checar_duplicados(linhas, chave, arquivo, rel):
    vistos = {}
    for linha in linhas:
        valor = linha.get(chave)
        if valor is None:
            continue
        if valor in vistos:
            rel.erro("CSV-08", arquivo,
                     f"{chave} duplicado: '{valor}' (primeiro na linha {vistos[valor]})",
                     linha["_linha"], chave)
        vistos[valor] = linha["_linha"]
    return set(vistos)


def faixa(rel, arquivo, linha, coluna, valor, minimo=None, maximo=None,
          aviso_acima=None, aviso_abaixo=None):
    if valor is None:
        return
    if minimo is not None and valor < minimo:
        rel.erro("NUM-01", arquivo, f"{coluna}={valor} abaixo do minimo {minimo}",
                 linha, coluna)
    if maximo is not None and valor > maximo:
        rel.erro("NUM-01", arquivo, f"{coluna}={valor} acima do maximo {maximo}",
                 linha, coluna)
    if aviso_acima is not None and valor > aviso_acima:
        rel.aviso("NUM-02", arquivo,
                  f"{coluna}={valor} acima da faixa observada na fonte ({aviso_acima}); conferir",
                  linha, coluna)
    if aviso_abaixo is not None and valor < aviso_abaixo:
        rel.aviso("NUM-02", arquivo,
                  f"{coluna}={valor} abaixo da faixa observada na fonte ({aviso_abaixo}); conferir",
                  linha, coluna)


def validar_conteudo(t, escopo, rel):
    herois = {h["id"]: h for h in t["herois"] if h.get("id")}
    inimigos = {i["id"]: i for i in t["inimigos"] if i.get("id")}
    chefoes = {c["id"]: c for c in t["chefoes"] if c.get("id")}
    fases = {f["numero"]: f for f in t["fases"] if f.get("numero") is not None}

    checar_duplicados(t["herois"], "id", "herois.csv", rel)
    checar_duplicados(t["inimigos"], "id", "inimigos.csv", rel)
    checar_duplicados(t["ataques"], "id", "ataques.csv", rel)
    checar_duplicados(t["chefoes"], "id", "chefoes.csv", rel)
    checar_duplicados(t["fases"], "numero", "fases.csv", rel)
    checar_duplicados(t["fases"], "id", "fases.csv", rel)

    # --- decisoes travadas: herois e auras
    for h in t["herois"]:
        if h.get("id") not in HEROIS_TRAVADOS:
            rel.erro("TRAV-01", "herois.csv",
                     f"heroi fora dos 5 travados: '{h.get('id')}'", h["_linha"], "id")
        elif h.get("cor_aura") != HEROIS_TRAVADOS[h["id"]]:
            rel.erro("TRAV-01", "herois.csv",
                     f"aura de {h['id']} deve ser '{HEROIS_TRAVADOS[h['id']]}', "
                     f"esta '{h.get('cor_aura')}'", h["_linha"], "cor_aura")
        faixa(rel, "herois.csv", h["_linha"], "hp_max", h.get("hp_max"), minimo=1)
        faixa(rel, "herois.csv", h["_linha"], "aura_max", h.get("aura_max"), minimo=1)
        faixa(rel, "herois.csv", h["_linha"], "janela_combo_s",
              h.get("janela_combo_s"), minimo=0.1, aviso_acima=3)

    # --- inimigos
    for i in t["inimigos"]:
        if i.get("arquetipo") not in ARQUETIPOS:
            rel.erro("NUM-03", "inimigos.csv",
                     f"arquetipo invalido: '{i.get('arquetipo')}' "
                     f"(esperado um de {sorted(ARQUETIPOS)})", i["_linha"], "arquetipo")
        faixa(rel, "inimigos.csv", i["_linha"], "estagio", i.get("estagio"), 1, 5)
        faixa(rel, "inimigos.csv", i["_linha"], "hp_max", i.get("hp_max"),
              minimo=1, aviso_acima=300)
        faixa(rel, "inimigos.csv", i["_linha"], "velocidade_ms",
              i.get("velocidade_ms"), minimo=0, aviso_acima=7)
        faixa(rel, "inimigos.csv", i["_linha"], "cooldown_ataque_s",
              i.get("cooldown_ataque_s"), minimo=0, aviso_acima=30)
        faixa(rel, "inimigos.csv", i["_linha"], "aura_recompensa",
              i.get("aura_recompensa"), minimo=0, maximo=100)
        if i.get("telegrafia_s") is not None and i["telegrafia_s"] < TELEGRAFIA_MINIMA_S:
            rel.erro("NUM-04", "inimigos.csv",
                     f"telegrafia {i['telegrafia_s']}s abaixo do minimo "
                     f"{TELEGRAFIA_MINIMA_S}s (03, principio 5)",
                     i["_linha"], "telegrafia_s")

    # --- ataques (referencias, faixas, Slot 4 = aura cheia)
    donos = {"heroi": herois, "inimigo": inimigos, "chefao": chefoes}
    for a in t["ataques"]:
        if a.get("dono_tipo") not in donos:
            rel.erro("REF-01", "ataques.csv",
                     f"dono_tipo invalido: '{a.get('dono_tipo')}'", a["_linha"], "dono_tipo")
        elif a.get("dono_id") not in donos[a["dono_tipo"]]:
            rel.erro("REF-01", "ataques.csv",
                     f"dono inexistente: {a['dono_tipo']} '{a.get('dono_id')}'",
                     a["_linha"], "dono_id")
        faixa(rel, "ataques.csv", a["_linha"], "dano", a.get("dano"),
              minimo=0, aviso_acima=60)
        faixa(rel, "ataques.csv", a["_linha"], "cooldown_s", a.get("cooldown_s"),
              minimo=0, aviso_acima=30)
        faixa(rel, "ataques.csv", a["_linha"], "custo_aura", a.get("custo_aura"),
              minimo=0, maximo=100)
        if a.get("telegrafia_s") is not None:
            minimo = TELEGRAFIA_PESADA_MINIMA_S if a.get("pesado") else TELEGRAFIA_MINIMA_S
            if a["telegrafia_s"] < minimo:
                rel.erro("NUM-04", "ataques.csv",
                         f"telegrafia {a['telegrafia_s']}s abaixo do minimo {minimo}s",
                         a["_linha"], "telegrafia_s")
        if a.get("tipo") == "slot_4" and a.get("dono_tipo") == "heroi":
            heroi = herois.get(a.get("dono_id"), {})
            if (a.get("custo_aura") is not None and heroi.get("aura_max") is not None
                    and a["custo_aura"] != heroi["aura_max"]):
                rel.erro("TRAV-02", "ataques.csv",
                         f"Ultimate (slot_4) deve custar a barra cheia "
                         f"({heroi['aura_max']}), custa {a['custo_aura']}",
                         a["_linha"], "custo_aura")
        if a.get("efeito_tipo") == "cura" and a.get("efeito_valor"):
            combo = sum(x["dano"] or 0 for x in t["ataques"]
                        if x.get("dono_tipo") == "heroi"
                        and str(x.get("tipo", "")).startswith("neutro"))
            if combo and a["efeito_valor"] > combo:
                rel.aviso("NUM-05", "ataques.csv",
                          f"cura de {a['efeito_valor']} supera o combo neutro "
                          f"completo ({combo}); risco de luta infinita (03, fase 6)",
                          a["_linha"], "efeito_valor")

    # --- chefoes
    for c in t["chefoes"]:
        faixa(rel, "chefoes.csv", c["_linha"], "fase", c.get("fase"), 1, TOTAL_FASES)
        faixa(rel, "chefoes.csv", c["_linha"], "hp_max", c.get("hp_max"),
              minimo=1, aviso_abaixo=100, aviso_acima=5000)
        limiares = c.get("limiares_fase") or []
        if limiares != sorted(limiares, reverse=True) or any(
                not 0 < x < 1 for x in limiares):
            rel.erro("NUM-06", "chefoes.csv",
                     f"limiares_fase devem ser decrescentes entre 0 e 1: {limiares}",
                     c["_linha"], "limiares_fase")
        if c.get("invocacao_inimigo_id") and c["invocacao_inimigo_id"] not in inimigos:
            rel.erro("REF-02", "chefoes.csv",
                     f"invocacao de inimigo inexistente: '{c['invocacao_inimigo_id']}'",
                     c["_linha"], "invocacao_inimigo_id")
        if (c.get("invocacao_max_simultaneos") is not None
                and c.get("invocacao_max_total") is not None
                and c["invocacao_max_simultaneos"] > c["invocacao_max_total"]):
            rel.erro("NUM-06", "chefoes.csv",
                     "invocacao_max_simultaneos maior que invocacao_max_total",
                     c["_linha"], "invocacao_max_simultaneos")
        if c.get("id") == "lucifer":
            if c.get("fase") != FASE_LUCIFER:
                rel.erro("TRAV-03", "chefoes.csv",
                         f"Lucifer deve estar na fase {FASE_LUCIFER}, esta na {c.get('fase')}",
                         c["_linha"], "fase")
            if limiares and limiares != [LIMIAR_LUCIFER]:
                rel.erro("TRAV-03", "chefoes.csv",
                         f"Lucifer transiciona aos 50% (limiares=[0.5]), esta {limiares}",
                         c["_linha"], "limiares_fase")

    # --- fases
    for f in t["fases"]:
        faixa(rel, "fases.csv", f["_linha"], "numero", f.get("numero"), 1, TOTAL_FASES)
        faixa(rel, "fases.csv", f["_linha"], "estagio", f.get("estagio"), 1, 5)
        if f.get("numero") is not None and f.get("id") != f"fase_{f['numero']:03d}":
            rel.erro("NOM-03", "fases.csv",
                     f"id deve ser fase_{f['numero']:03d}, esta '{f.get('id')}'",
                     f["_linha"], "id")
        faixa(rel, "fases.csv", f["_linha"], "max_ativos", f.get("max_ativos"),
              minimo=1, maximo=MAX_ATIVOS_TETO)
        if (f.get("duracao_alvo_min_s") is not None
                and f.get("duracao_alvo_max_s") is not None):
            if f["duracao_alvo_min_s"] > f["duracao_alvo_max_s"]:
                rel.erro("NUM-07", "fases.csv", "duracao minima maior que a maxima",
                         f["_linha"], "duracao_alvo_min_s")
            if f["duracao_alvo_max_s"] > 300 or f["duracao_alvo_min_s"] < 180:
                rel.aviso("NUM-07", "fases.csv",
                          "duracao fora do alvo de 3-5 min (03, decisoes inegociaveis)",
                          f["_linha"], "duracao_alvo_max_s")
        if f.get("novidade_inimigo_id") and f["novidade_inimigo_id"] not in inimigos:
            rel.erro("REF-03", "fases.csv",
                     f"novidade_inimigo_id inexistente: '{f['novidade_inimigo_id']}'",
                     f["_linha"], "novidade_inimigo_id")
        if f.get("chefao_id") and f["chefao_id"] not in chefoes:
            rel.erro("REF-03", "fases.csv",
                     f"chefao_id inexistente: '{f['chefao_id']}'",
                     f["_linha"], "chefao_id")
        if f.get("chefao_id") in chefoes:
            chefao = chefoes[f["chefao_id"]]
            if chefao.get("fase") != f.get("numero"):
                rel.erro("REF-03", "fases.csv",
                         f"chefao {f['chefao_id']} esta na fase {chefao.get('fase')} "
                         f"em chefoes.csv, mas aparece na fase {f.get('numero')}",
                         f["_linha"], "chefao_id")

    # --- ondas: referencias, introducao gradual, pressao, total
    ondas_por_fase = {}
    for o in t["fase_ondas"]:
        if o.get("fase_numero") not in fases:
            rel.erro("REF-04", "fase_ondas.csv",
                     f"fase inexistente: {o.get('fase_numero')}",
                     o["_linha"], "fase_numero")
        if o.get("inimigo_id") not in inimigos:
            rel.erro("REF-04", "fase_ondas.csv",
                     f"inimigo inexistente: '{o.get('inimigo_id')}'",
                     o["_linha"], "inimigo_id")
            continue
        faixa(rel, "fase_ondas.csv", o["_linha"], "quantidade",
              o.get("quantidade"), minimo=1)
        inimigo = inimigos[o["inimigo_id"]]
        if (o.get("fase_numero") is not None
                and inimigo.get("fase_introducao") is not None
                and o["fase_numero"] < inimigo["fase_introducao"]):
            rel.erro("NUM-08", "fase_ondas.csv",
                     f"{o['inimigo_id']} so e introduzido na fase "
                     f"{inimigo['fase_introducao']}, mas aparece na {o['fase_numero']}",
                     o["_linha"], "inimigo_id")
        ondas_por_fase.setdefault(o["fase_numero"], []).append(o)
    for numero, ondas in ondas_por_fase.items():
        fase = fases.get(numero, {})
        por_ordem = {}
        for o in ondas:
            por_ordem.setdefault(o["ordem"], []).append(o)
        for ordem, grupo in por_ordem.items():
            pressao = sum((o["quantidade"] or 0)
                          * (inimigos[o["inimigo_id"]].get("peso_pressao") or 1)
                          for o in grupo)
            if fase.get("max_ativos") is not None and pressao > fase["max_ativos"]:
                rel.erro("NUM-09", "fase_ondas.csv",
                         f"fase {numero} onda {ordem}: pressao {pressao} acima "
                         f"de max_ativos {fase['max_ativos']}",
                         grupo[0]["_linha"], "quantidade")
            controle = sum(o["quantidade"] or 0 for o in grupo
                           if inimigos[o["inimigo_id"]].get("arquetipo")
                           in ("controller", "support"))
            if controle > MAX_CONTROLE_SUPORTE_SIMULTANEOS:
                rel.erro("NUM-09", "fase_ondas.csv",
                         f"fase {numero} onda {ordem}: {controle} inimigos de "
                         f"controle/suporte simultaneos (teto "
                         f"{MAX_CONTROLE_SUPORTE_SIMULTANEOS})",
                         grupo[0]["_linha"], "quantidade")
        if fase.get("ondas_status") == "completo":
            total = sum(o["quantidade"] or 0 for o in ondas)
            if (fase.get("inimigos_total_esperado") is not None
                    and total != fase["inimigos_total_esperado"]):
                rel.erro("NUM-10", "fase_ondas.csv",
                         f"fase {numero}: ondas somam {total} inimigos, "
                         f"fases.csv espera {fase['inimigos_total_esperado']}",
                         ondas[0]["_linha"], "quantidade")

    # --- escopo
    if escopo == "fatia-vertical":
        numeros = sorted(fases)
        if numeros != list(range(1, 11)):
            rel.erro("TRAV-04", "fases.csv",
                     f"fatia vertical exige fases 1-10 contiguas; encontradas {numeros}")
        estagio1 = [i for i in t["inimigos"] if i.get("estagio") == 1]
        if len(estagio1) != INIMIGOS_POR_ESTAGIO:
            rel.erro("TRAV-04", "inimigos.csv",
                     f"Estagio 1 deve ter {INIMIGOS_POR_ESTAGIO} inimigos; "
                     f"encontrados {len(estagio1)}")
        arquetipos = {i.get("arquetipo") for i in estagio1}
        if arquetipos != ARQUETIPOS:
            rel.aviso("TRAV-04", "inimigos.csv",
                      f"arquétipos do Estagio 1 incompletos/duplicados: {sorted(a for a in arquetipos if a)}")
        guardiao = chefoes.get("guardiao_da_floresta")
        if not guardiao or guardiao.get("fase") != 10:
            rel.erro("TRAV-04", "chefoes.csv",
                     "Guardiao da Floresta deve ser o chefao da fase 10")
        libras = herois.get("libras")
        if not libras or libras.get("status") != "completo" \
                or not libras.get("jogavel_fatia_vertical"):
            rel.erro("TRAV-04", "herois.csv",
                     "Libras deve estar completo e jogavel na fatia vertical")
    else:  # completo
        if len(fases) != TOTAL_FASES:
            rel.erro("TRAV-05", "fases.csv",
                     f"jogo completo exige {TOTAL_FASES} fases; encontradas {len(fases)}")
        if len(chefoes) != TOTAL_CHEFOES:
            rel.erro("TRAV-05", "chefoes.csv",
                     f"jogo completo exige {TOTAL_CHEFOES} chefoes; encontrados {len(chefoes)}")
        if len(inimigos) != TOTAL_INIMIGOS_COMUNS:
            rel.erro("TRAV-05", "inimigos.csv",
                     f"jogo completo exige {TOTAL_INIMIGOS_COMUNS} inimigos comuns; "
                     f"encontrados {len(inimigos)}")
        if set(herois) != set(HEROIS_TRAVADOS):
            rel.erro("TRAV-05", "herois.csv",
                     f"jogo completo exige os 5 herois; encontrados {sorted(herois)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("raiz", type=Path)
    parser.add_argument("--modo", choices=["dados", "pacote", "projeto"],
                        default="dados")
    parser.add_argument("--escopo", choices=["fatia-vertical", "completo"],
                        default="fatia-vertical")
    parser.add_argument("--estrito", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()

    raiz = args.raiz
    if not raiz.is_dir():
        print(f"erro: '{raiz}' nao e uma pasta", file=sys.stderr)
        return 2
    dir_dados = raiz / "dados" if (raiz / "dados").is_dir() else raiz

    rel = Relatorio()
    validar_nomenclatura(raiz, rel)
    if args.modo in OBRIGATORIOS:
        for relativo in OBRIGATORIOS[args.modo]:
            if not (raiz / relativo).exists():
                rel.erro("PAC-01", relativo, "arquivo obrigatorio ausente")
    tabelas = carregar_tabelas(dir_dados, rel)
    validar_conteudo(tabelas, args.escopo, rel)

    if args.modo == "projeto":
        for nome in ("herois", "inimigos", "chefoes"):
            for linha in tabelas[nome]:
                cena = linha.get("cena_visual") or linha.get("cena")
                if cena and not (raiz / cena.removeprefix("res://")).exists():
                    rel.erro("REF-06", f"{nome}.csv",
                             f"cena referenciada nao existe no projeto: {cena}",
                             linha["_linha"], "cena")

    if args.json:
        print(json.dumps({"erros": len(rel.erros), "avisos": len(rel.avisos),
                          "achados": rel.achados}, ensure_ascii=False, indent=2))
    else:
        for a in rel.achados:
            local = a["arquivo"]
            if a["linha"]:
                local += f":{a['linha']}"
            if a["coluna"]:
                local += f" [{a['coluna']}]"
            print(f"[{a['nivel']}] {a['codigo']} {local} - {a['mensagem']}")
        print(f"\nResumo: {len(rel.erros)} erro(s), {len(rel.avisos)} aviso(s) "
              f"(modo={args.modo}, escopo={args.escopo})")
        if not rel.erros:
            print("OK: nenhum erro de consistencia.")
    if rel.erros or (args.estrito and rel.avisos):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
