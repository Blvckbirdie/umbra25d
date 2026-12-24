#!/usr/bin/env python3
"""Conversor CSV -> JSON de dados/tuning do Umbra25D (prototipo, so stdlib).

Uso:
  python3 csv_para_umbra.py <pasta_dados> <pasta_saida>
                            [--dry-run] [--forcar] [--sem-validar]
                            [--ferramentas-legado DIR]

Substitui csv_para_tres.py (Godot 4) na reconciliacao para o Umbra25D
(decisao de 2026-12-24; especificacao em ../03-pipeline-dados-umbra25d.md).

Entrada: as 6 tabelas CSV canonicas (herois, inimigos, ataques, chefoes,
fases, fase_ondas) com os esquemas de agentes-m/ferramentas/esquemas.py.
Saida deterministica (mesma entrada = mesmos bytes) em <saida>/:
  herois.json, inimigos.json, ataques.json, chefoes.json, fases.json
  (fase_ondas aninhado em fases.json como "ondas"), .geracao.json
  (manifesto com sha256 de cada arquivo gerado e de cada CSV de origem).

Por que JSON e nao .uscene: o dossie do Umbra25D v1.1.0 cita JSON +
TuningHotReloader (umbra::scene) e .uscene deterministico, mas nao expoe
a sintaxe interna de nenhum dos dois. Este prototipo gera JSON com os
nomes de campo canonicos do CSV (snake_case pt-BR) e referencias logicas
de cena/asset; o mapeamento final para as chaves que o TuningHotReloader
espera e a geracao de .uscene de fases/ondas ficam pendentes de amostra
do repositorio (ver especificacao, secao "confirmar no repo"). Nenhum
formato interno do motor e inventado aqui.

Regras herdadas de csv_para_tres.py:
- Validacao antes de escrever: roda validar_pacote.py (modo dados) sobre
  a pasta de dados; com erro, nada e escrito (sem saida parcial).
- Linha com status != completo e pulada e relatada, nunca inventada
  (fases: linha completa entra mesmo com ondas_status parcial, com as
  ondas existentes e o campo ondas_status preservado).
- Campo vazio e omitido do JSON e relatado como omissao.
- Manifesto .geracao.json: arquivo gerado editado a mao nao e
  sobrescrito sem --forcar. Ajuste sempre no CSV.
- Escrita atomica (temporario + rename).

Transformacoes de campo:
- Tipos conforme esquemas.py (inteiro/decimal/booleano/lista_decimal).
- knockback_x + knockback_y -> "knockback": {"x": ..., "y": ...}
  (so quando os dois existem).
- caminho_res (res://scenes/.../x.tscn) -> referencia logica sem
  prefixo/extensao Godot (ver ref_logica()): remove "res://", o
  "scenes/" inicial e a extensao, ex.:
  res://scenes/enemies/estagio1/lobo_de_raizes.tscn
  -> enemies/estagio1/lobo_de_raizes. E uma proposta de referencia
  logica a confirmar contra a convencao de assets do repo Umbra25D.
- "nota" e editorial: nao entra no JSON de tuning.
Exit: 0 ok, 1 erro de dados/validacao/conflito, 2 uso incorreto.
"""
import argparse
import hashlib
import importlib.util
import json
import subprocess
import sys
from pathlib import Path

SCHEMA_VERSION = 1
TABELAS_JSON = ["herois", "inimigos", "ataques", "chefoes", "fases"]
CAMPOS_EDITORIAIS = {"nota"}


def localizar_legado(explicito):
    """Pasta com esquemas.py/validar_pacote.py (agentes-m/ferramentas)."""
    candidatos = []
    if explicito:
        candidatos.append(Path(explicito))
    aqui = Path(__file__).resolve().parent
    candidatos += [
        aqui,
        aqui / ".." / ".." / "agentes-m" / "ferramentas",
        aqui / "agentes-m" / "ferramentas",
        Path.cwd() / "agentes-m" / "ferramentas",
    ]
    for c in candidatos:
        if (c / "esquemas.py").exists() and (c / "validar_pacote.py").exists():
            return c.resolve()
    return None


def carregar_modulo(nome, caminho):
    spec = importlib.util.spec_from_file_location(nome, caminho)
    modulo = importlib.util.module_from_spec(spec)
    sys.modules[nome] = modulo
    spec.loader.exec_module(modulo)
    return modulo


def ref_logica(valor):
    """res://scenes/enemies/estagio1/x.tscn -> enemies/estagio1/x (proposta)."""
    v = valor
    if v.startswith("res://"):
        v = v[len("res://"):]
    if v.startswith("scenes/"):
        v = v[len("scenes/"):]
    for ext in (".tscn", ".tres", ".gd"):
        if v.endswith(ext):
            v = v[: -len(ext)]
    return v


def converter_linha(linha, esquema, converter):
    """Retorna (registro, omissoes) com tipos do esquema aplicados."""
    registro, omissoes = {}, []
    for coluna, (tipo, _obrig) in esquema["colunas"].items():
        if coluna in CAMPOS_EDITORIAIS:
            continue
        bruto = linha.get(coluna, "")
        if bruto == "" or bruto is None:
            omissoes.append(coluna)
            continue
        valor = converter(bruto, tipo) if isinstance(bruto, str) else bruto
        if tipo == "caminho_res":
            valor = ref_logica(valor)
        registro[coluna] = valor
    kx, ky = registro.pop("knockback_x", None), registro.pop("knockback_y", None)
    if kx is not None and ky is not None:
        registro["knockback"] = {"x": kx, "y": ky}
    elif "knockback_x" in esquema["colunas"] and (kx is None) != (ky is None):
        omissoes.append("knockback (so um componente preenchido)")
    return registro, omissoes


def json_deterministico(obj):
    return json.dumps(obj, ensure_ascii=False, indent=2, sort_keys=True) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("pasta_dados", type=Path)
    parser.add_argument("pasta_saida", type=Path)
    parser.add_argument("--dry-run", action="store_true",
                        help="mostra o que geraria, nao escreve nada")
    parser.add_argument("--forcar", action="store_true",
                        help="sobrescreve JSON editado a mao apos a geracao")
    parser.add_argument("--sem-validar", action="store_true",
                        help="pula validar_pacote.py (nao recomendado)")
    parser.add_argument("--ferramentas-legado", type=Path, default=None,
                        help="pasta com esquemas.py/validar_pacote.py")
    args = parser.parse_args()

    if not args.pasta_dados.is_dir():
        print(f"erro: '{args.pasta_dados}' nao e uma pasta", file=sys.stderr)
        return 2
    legado = localizar_legado(args.ferramentas_legado)
    if legado is None:
        print("erro: esquemas.py/validar_pacote.py nao encontrados; "
              "use --ferramentas-legado", file=sys.stderr)
        return 2
    sys.path.insert(0, str(legado))
    esquemas = carregar_modulo("esquemas", legado / "esquemas.py")
    validador = carregar_modulo("validar_pacote", legado / "validar_pacote.py")
    ESQUEMAS = esquemas.ESQUEMAS

    if not args.sem_validar:
        proc = subprocess.run(
            [sys.executable, str(legado / "validar_pacote.py"),
             str(args.pasta_dados)],
            capture_output=True, text=True)
        sys.stdout.write(proc.stdout)
        sys.stderr.write(proc.stderr)
        if proc.returncode != 0:
            print("\nABORTADO: validacao reprovou; nenhum arquivo gerado.")
            return 1

    # Le e converte tudo em memoria antes de escrever qualquer arquivo.
    rel = validador.Relatorio()
    tabelas, hashes_origem = {}, {}
    for nome, esquema in ESQUEMAS.items():
        caminho = args.pasta_dados / esquema["arquivo"]
        if not caminho.exists():
            print(f"[ERRO] tabela ausente: {caminho}", file=sys.stderr)
            return 1
        hashes_origem[esquema["arquivo"]] = hashlib.sha256(
            caminho.read_bytes()).hexdigest()
        linhas, _cab = validador.ler_csv(caminho, rel)
        tabelas[nome] = linhas
    if rel.erros:
        for e in rel.erros:
            print(f"[ERRO] {e['codigo']} {e['arquivo']}: {e['mensagem']}")
        print("\nABORTADO: erro de leitura; nenhum arquivo gerado.")
        return 1

    saidas, pulados, total_omissoes = {}, 0, 0
    for tabela in TABELAS_JSON:
        esquema = ESQUEMAS[tabela]
        registros = []
        for linha in tabelas[tabela]:
            ident = linha.get("id", linha.get("numero", "?"))
            if linha.get("status") != "completo":
                print(f"[PULADO] {tabela}/{ident}: status={linha.get('status')}")
                pulados += 1
                continue
            registro, omissoes = converter_linha(
                linha, esquema, validador.converter)
            if omissoes:
                total_omissoes += 1
                print(f"[AVISO] {tabela}/{ident}: campos omitidos "
                      f"(vazios no CSV): {', '.join(omissoes)}")
            registros.append(registro)
        if tabela == "fases":
            ondas_por_fase = {}
            for linha in tabelas["fase_ondas"]:
                onda, _om = converter_linha(
                    linha, ESQUEMAS["fase_ondas"], validador.converter)
                ondas_por_fase.setdefault(onda.pop("fase_numero"), []).append(onda)
            for registro in registros:
                registro["ondas"] = sorted(
                    ondas_por_fase.get(registro["numero"], []),
                    key=lambda o: o["ordem"])
            registros.sort(key=lambda r: r["numero"])
        else:
            registros.sort(key=lambda r: r["id"])
        saidas[f"{tabela}.json"] = json_deterministico({
            "schema_version": SCHEMA_VERSION,
            "tabela": tabela,
            "registros": registros,
        })
        print(f"[OK] {tabela}: {len(registros)} registro(s) completo(s)")

    manifesto_caminho = args.pasta_saida / ".geracao.json"
    manifesto_antigo = {}
    if manifesto_caminho.exists():
        manifesto_antigo = json.loads(
            manifesto_caminho.read_text(encoding="utf-8"))
    hashes_antigos = manifesto_antigo.get("arquivos", {})

    conflitos, gerados = [], 0
    novo_manifesto = {
        "schema_version": SCHEMA_VERSION,
        "gerador": "csv_para_umbra.py",
        "origem_sha256": hashes_origem,
        "arquivos": {},
    }
    for nome_arquivo, conteudo in sorted(saidas.items()):
        destino = args.pasta_saida / nome_arquivo
        hash_novo = hashlib.sha256(conteudo.encode()).hexdigest()
        novo_manifesto["arquivos"][nome_arquivo] = hash_novo
        if destino.exists() and not args.forcar:
            hash_atual = hashlib.sha256(destino.read_bytes()).hexdigest()
            if hash_atual != hash_novo and hashes_antigos.get(nome_arquivo) != hash_atual:
                conflitos.append(nome_arquivo)
                print(f"[CONFLITO] {nome_arquivo}: editado a mao desde a "
                      f"ultima geracao; use --forcar para sobrescrever")
                continue
        if args.dry_run:
            print(f"[DRY-RUN] geraria {destino} ({len(conteudo.encode())} bytes)")
        else:
            destino.parent.mkdir(parents=True, exist_ok=True)
            temporario = destino.with_suffix(".json.tmp")
            temporario.write_text(conteudo, encoding="utf-8", newline="\n")
            temporario.replace(destino)
            print(f"[GERADO] {destino} ({len(conteudo.encode())} bytes)")
        gerados += 1

    if not args.dry_run and gerados and not conflitos:
        manifesto_caminho.write_text(
            json_deterministico(novo_manifesto), encoding="utf-8", newline="\n")
        print(f"[GERADO] {manifesto_caminho}")

    print(f"\nResumo: {gerados} arquivo(s) JSON, {pulados} linha(s) "
          f"pulada(s) (status != completo), {total_omissoes} registro(s) "
          f"com omissoes, {len(conflitos)} conflito(s)")
    return 1 if conflitos else 0


if __name__ == "__main__":
    sys.exit(main())
