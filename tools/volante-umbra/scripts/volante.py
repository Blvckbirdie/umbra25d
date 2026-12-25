#!/usr/bin/env python3
"""Volante do Umbra — mente de direção do Blood Song.

Motor sem volante não anda no caminho: este programa guarda o cânone,
diz o próximo passo, confere retornos, aplica o portão visual do autor,
entrega o próximo prompt na sequência e mostra os portões de aceite.
O estúdio de imagem executa a arte; o volante decide e confere.
"""
import argparse, json, re, sys
from pathlib import Path

BASE = Path(__file__).resolve().parent.parent
CANON = BASE / "dados" / "canon.json"

def canon():
    return json.loads(CANON.read_text(encoding="utf-8"))

def cmd_direcao(c, _):
    e = c["estado"]
    print(f"# Direção — {c['jogo']} (cânone de {c['atualizado']})")
    print(f"\nOnde estamos: {e['onde_estamos']}")
    print(f"\nPróximo passo: {e['proximo_passo']}")
    print("\nQuem faz o quê:")
    for k, v in e["quem_faz"].items():
        print(f"  - {k}: {v}")
    print("\nBloqueios:")
    for b in e["bloqueios"]:
        print(f"  - {b}")
    print(f"\nPiso de testes vigente: ctest ≥ {c['piso_ctest']['total']} checks, 0 falhas (só pode subir).")
    print("Critério visual: " + c["criterio_visual"])
    return 0

def cmd_conferir(c, a):
    texto = Path(a.arquivo).read_text(encoding="utf-8", errors="replace") if a.arquivo != "-" else sys.stdin.read()
    achados = []
    for regra in c["regras_conferir"]:
        for m in re.finditer(regra["padrao"], texto, re.IGNORECASE):
            linha = texto.count("\n", 0, m.start()) + 1
            achados.append((regra["severidade"], regra["id"], linha, m.group(0)[:80], regra["msg"]))
    if not achados:
        print("CONFERIDO: nenhuma divergência do cânone encontrada.")
        return 0
    print(f"DIVERGÊNCIAS ({len(achados)}):")
    for sev, rid, linha, trecho, msg in achados:
        print(f"  [{sev}] linha {linha} ({rid}): “{trecho}” — {msg}")
    return 1 if any(s == "alta" for s, *_ in achados) else 0

def cmd_visual(c, a):
    from PIL import Image
    im = Image.open(a.imagem).convert("RGB")
    pequeno = im.resize((256, 256))
    px = list(pequeno.getdata())
    lum = sorted(0.2126*r + 0.7152*g + 0.0722*b for r, g, b in px)
    contraste = (lum[int(.95*len(lum))] - lum[int(.05*len(lum))]) / 255
    # textura: energia de borda horizontal/vertical média
    g = pequeno.convert("L"); gp = list(g.getdata()); w = 256
    bordas = [abs(gp[y*w+x]-gp[y*w+x-1]) for y in range(w) for x in range(1, w)]
    textura = (sum(bordas)/len(bordas)) / 255
    from collections import Counter
    cores = Counter((r//16, gg//16, b//16) for r, gg, b in px)
    chapado = sum(n for _, n in cores.most_common(5)) / len(px)
    v = c["visual"]; motivos = []
    if contraste < v["contraste_min"]: motivos.append(f"contraste baixo ({contraste:.2f} < {v['contraste_min']})")
    if textura < v["textura_min"]: motivos.append(f"sem textura/definição (energia de borda {textura:.3f} < {v['textura_min']})")
    if chapado > v["chapado_max"]: motivos.append(f"chapado/quadrado: {chapado:.0%} da tela em 5 cores dominantes (> {v['chapado_max']:.0%})")
    print(f"Medições: contraste={contraste:.2f} textura={textura:.3f} chapado={chapado:.0%} cores_unicas≈{len(cores)}")
    if motivos:
        print("VEREDITO: REPROVADO no portão visual — " + "; ".join(motivos))
        print("Critério do autor: " + c["criterio_visual"])
        return 1
    print("VEREDITO: passa na triagem do portão visual (textura, definição e contraste presentes).")
    print("Aprovação final de arte continua sendo do autor.")
    return 0

def cmd_prompt(c, a):
    prompts = c["estado"]["prompts"]
    prox = next((p for p in prompts if p["status"].startswith("próximo")), None)
    print("Sequência do Marco 0 (não pular, não repetir):")
    for p in prompts:
        print(f"  Prompt {p['n']} — {p['nome']}: {p['status']}")
    if not prox:
        print("\nNenhum prompt marcado como próximo no cânone; atualize dados/canon.json.")
        return 0
    print(f"\nPróximo a entregar: Prompt {prox['n']} — {prox['nome']}")
    print(f"Piso que o prompt deve carregar: ctest ≥ {c['piso_ctest']['total']} checks, 0 falhas.")
    arquivo = BASE / "dados" / f"prompt-{prox['n'].replace('.', '-')}.md"
    if arquivo.exists():
        print("\n--- texto pronto para colar ---\n")
        print(arquivo.read_text(encoding="utf-8"))
    else:
        print(f"\nTexto ainda não gravado em {arquivo.name}: quem prepara (Amy) grava o prompt")
        print("validado ali e o volante passa a entregá-lo sem pular etapa.")
    return 0

def cmd_portao(c, a):
    nomes = {"marco0": "Marco 0 — fundação técnica", "alaric_jogavel": "Alaric jogável",
             "fatia_1_10": "Fatia vertical 1–10"}
    for chave, itens in c["portoes"].items():
        if a.marco and a.marco != chave: continue
        feitos = sum(1 for i in itens if i["feito"])
        print(f"\n## {nomes[chave]} — {feitos}/{len(itens)}")
        for i in itens:
            marca = "x" if i["feito"] else " "
            dono = "  [só o autor aprova]" if i["autor"] else ""
            print(f"  [{marca}] {i['item']}{dono}")
    return 0

def main():
    p = argparse.ArgumentParser(description="Volante do Umbra — direção e segurança do Blood Song")
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("direcao", help="onde estamos, próximo passo, quem faz, bloqueios")
    pc = sub.add_parser("conferir", help="valida relatório/diff/documento contra o cânone")
    pc.add_argument("arquivo", help="arquivo de texto, ou - para stdin")
    pv = sub.add_parser("visual", help="portão visual do autor sobre uma captura")
    pv.add_argument("imagem")
    sub.add_parser("prompt", help="próximo prompt da sequência, pronto para colar")
    pp = sub.add_parser("portao", help="checklist de aceite por marco")
    pp.add_argument("marco", nargs="?", choices=["marco0", "alaric_jogavel", "fatia_1_10"])
    a = p.parse_args()
    c = canon()
    return {"direcao": cmd_direcao, "conferir": cmd_conferir, "visual": cmd_visual,
            "prompt": cmd_prompt, "portao": cmd_portao}[a.cmd](c, a)

if __name__ == "__main__":
    sys.exit(main())
