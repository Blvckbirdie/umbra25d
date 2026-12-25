#!/usr/bin/env python3
"""Estúdio de imagem de jogo — pipeline programável tipo Pixart/Photoshop.

Subcomandos: fundo, folha, transformar, compor, cor, gif, atlas, revisar.
Dependência única: Pillow. Regras do Blood Song embutidas nos padrões:
fundo transparente, proporção travada, 12 quadros, dano localizado.
"""
import argparse, colorsys, json, math, os, sys
from collections import deque
from PIL import Image, ImageDraw, ImageEnhance, ImageFilter, ImageOps

# ---------- utilidades ----------
def erro(msg): print(f"erro: {msg}", file=sys.stderr); sys.exit(2)
def faixa(nome,v,lo,hi):
    if v is None: return v
    if not math.isfinite(v) or not (lo<=v<=hi): erro(f"--{nome} deve estar entre {lo} e {hi} (recebido: {v})")
    return v
def parse_cor(txt,nome="cor"):
    t=txt.strip()
    try:
        if t.startswith("#") and len(t)==7: return tuple(int(t[i:i+2],16) for i in (1,3,5))
        c=tuple(int(x) for x in t.split(","))
    except ValueError: erro(f"--{nome} inválida: {txt!r} (use R,G,B ou #RRGGBB)")
    if len(c)!=3 or any(not 0<=v<=255 for v in c): erro(f"--{nome} inválida: {txt!r} (use R,G,B 0-255 ou #RRGGBB)")
    return c
def abrir(p):
    try:
        im=Image.open(p)
        if getattr(im,"n_frames",1)>1: print(f"aviso: {p} é animado; usando só o 1º quadro",file=sys.stderr)
        return im.convert("RGBA")
    except Exception as e: erro(f"não consegui abrir {p}: {e}")
def guarda_saida(entrada,saida,exts=(".png",".webp")):
    if os.path.abspath(entrada)==os.path.abspath(saida): erro("saída igual à entrada sobrescreveria a imagem aprovada")
    if exts and os.path.splitext(saida)[1].lower() not in exts: erro(f"saída deve ser {'/'.join(exts)} para preservar transparência: {saida}")
def salvar(im, p):
    os.makedirs(os.path.dirname(os.path.abspath(p)), exist_ok=True)
    im.save(p); print(f"OK {p} {im.size[0]}x{im.size[1]}")
def bbox_alfa(im, limiar=8):
    a = im.getchannel("A").point(lambda v: 255 if v > limiar else 0)
    return a.getbbox()
def recortar_conteudo(im, margem=0):
    bb = bbox_alfa(im)
    if not bb: return im
    x0,y0,x1,y1 = bb
    return im.crop((max(0,x0-margem), max(0,y0-margem),
                    min(im.width,x1+margem), min(im.height,y1+margem)))
def normalizar(im, tamanho=384, ancora="base", margem=0.04):
    """Canvas quadrado, proporção travada, âncora consistente (base|centro)."""
    if tamanho<8: erro("tamanho de normalização deve ser >= 8")
    if ancora not in ("base","centro"): erro(f"âncora inválida: {ancora} (base|centro)")
    if not 0<=margem<0.45: erro("margem deve estar entre 0 e 0.45")
    im = recortar_conteudo(im)
    alvo = max(1,int(tamanho*(1-2*margem)))
    esc = min(alvo/im.width, alvo/im.height)
    novo = im.resize((max(1,round(im.width*esc)), max(1,round(im.height*esc))),
                     Image.LANCZOS)
    canvas = Image.new("RGBA", (tamanho,tamanho), (0,0,0,0))
    x = (tamanho-novo.width)//2
    y = tamanho-novo.height-int(tamanho*margem) if ancora=="base" else (tamanho-novo.height)//2
    canvas.alpha_composite(novo, (x,y))
    return canvas

# ---------- fundo ----------
def dist_cor(c1, c2): return math.sqrt(sum((a-b)**2 for a,b in zip(c1[:3],c2[:3])))
def remover_fundo(im, cor=None, tolerancia=40, modo="flood", limpar_halo=2, forcar=False):
    im = im.copy(); px = im.load(); w,h = im.size
    cantos_alfa=[px[0,0][3],px[w-1,0][3],px[0,h-1][3],px[w-1,h-1][3]]
    if cor is None and not forcar and sum(a<200 for a in cantos_alfa)>=3:
        erro("imagem já parece transparente/semi-transparente; remover fundo destruiria o sujeito. Use --forcar se for intencional, ou --cor explícita")
    removidos=[0]
    if cor is None:  # cor dominante dos cantos
        cantos = [px[0,0],px[w-1,0],px[0,h-1],px[w-1,h-1]]
        cor = tuple(sum(c[i] for c in cantos)//4 for i in range(3))
    print(f"cor de fundo: {cor} tolerância {tolerancia} modo {modo}")
    if modo == "chroma":
        for y in range(h):
            for x in range(w):
                r,g,b,a = px[x,y]
                d = dist_cor((r,g,b), cor)
                if d < tolerancia: px[x,y] = (r,g,b,0); removidos[0]+=1
                elif d < tolerancia*1.8:  # borda suave
                    px[x,y] = (r,g,b,int(a*(d-tolerancia)/(tolerancia*0.8)))
    else:  # flood fill a partir das bordas — preserva cor igual dentro do sujeito
        visto = [[False]*w for _ in range(h)]; fila = deque()
        for x in range(w): fila += [(x,0),(x,h-1)]
        for y in range(h): fila += [(0,y),(w-1,y)]
        while fila:
            x,y = fila.popleft()
            if visto[y][x]: continue
            visto[y][x] = True
            r,g,b,a = px[x,y]
            if a==0 or dist_cor((r,g,b), cor) <= tolerancia:
                if a: removidos[0]+=1
                px[x,y] = (r,g,b,0)
                for dx,dy in ((1,0),(-1,0),(0,1),(0,-1)):
                    nx,ny = x+dx,y+dy
                    if 0<=nx<w and 0<=ny<h and not visto[ny][nx]: fila.append((nx,ny))
    pct=removidos[0]/(w*h)*100
    print(f"removidos {removidos[0]} px ({pct:.1f}%)")
    if pct==0: print("aviso: nada removido — cor/tolerância conferem?",file=sys.stderr)
    if pct>98: print("aviso: quase tudo removido — sujeito pode ter sido apagado",file=sys.stderr)
    if limpar_halo:  # halo só na vizinhança do removido, não na imagem inteira
        a = im.getchannel("A")
        mascara_removido = a.point(lambda v: 255 if v==0 else 0)
        for _ in range(limpar_halo): mascara_removido = mascara_removido.filter(ImageFilter.MaxFilter(3))
        erodido = a
        for _ in range(limpar_halo): erodido = erodido.filter(ImageFilter.MinFilter(3))
        im.putalpha(Image.composite(erodido, a, mascara_removido))
    return im

# ---------- cor ----------
def ajustar_cor(im, brilho=1.0, contraste=1.0, saturacao=1.0, matiz=0.0, temperatura=0.0):
    alfa = im.getchannel("A"); rgb = im.convert("RGB")
    if brilho != 1: rgb = ImageEnhance.Brightness(rgb).enhance(brilho)
    if contraste != 1: rgb = ImageEnhance.Contrast(rgb).enhance(contraste)
    if saturacao != 1: rgb = ImageEnhance.Color(rgb).enhance(saturacao)
    if matiz or temperatura:
        px = rgb.load()
        for y in range(rgb.height):
            for x in range(rgb.width):
                r,g,b = px[x,y]
                if temperatura:  # >0 quente, <0 frio
                    r = min(255,max(0,int(r+40*temperatura)))
                    b = min(255,max(0,int(b-40*temperatura)))
                if matiz:
                    hh,ss,vv = colorsys.rgb_to_hsv(r/255,g/255,b/255)
                    r,g,b = [int(c*255) for c in colorsys.hsv_to_rgb((hh+matiz)%1,ss,vv)]
                px[x,y] = (r,g,b)
    out = rgb.convert("RGBA"); out.putalpha(alfa); return out
def paleta(im, cores=16):
    alfa = im.getchannel("A")
    q = im.convert("RGB").quantize(colors=cores, method=Image.MEDIANCUT, dither=Image.Dither.NONE).convert("RGB")
    out = q.convert("RGBA"); out.putalpha(alfa); return out

# ---------- compor ----------
def aura(im, cor=(255,40,40), raio=18, forca=0.8):
    sil = Image.new("RGBA", im.size, cor+(0,))
    sil.putalpha(im.getchannel("A"))
    brilho = sil.filter(ImageFilter.GaussianBlur(raio))
    a = brilho.getchannel("A").point(lambda v: int(v*forca)); brilho.putalpha(a)
    base = Image.new("RGBA", im.size, (0,0,0,0))
    base.alpha_composite(brilho); base.alpha_composite(im); return base
def ferida(im, regiao="peito", intensidade=0.8):
    """Overlay de dano localizado: mancha escura + respingos na região do golpe."""
    regioes = {"cabeca":(0.5,0.18),"peito":(0.5,0.42),"braco-esq":(0.28,0.45),
               "braco-dir":(0.72,0.45),"pernas":(0.5,0.78),"costas":(0.5,0.4)}
    import unicodedata
    reg = unicodedata.normalize("NFKD",regiao.lower()).encode("ascii","ignore").decode()
    reg = {"bracos":"braco-esq","braco":"braco-esq"}.get(reg,reg)
    if reg not in regioes: erro(f"região inválida: {regiao} (válidas: {', '.join(regioes)})")
    if not 0<intensidade<=1: erro("--intensidade deve estar entre 0 (exclusivo) e 1")
    cx,cy = regioes[reg]; w,h = im.size
    bb=bbox_alfa(im)
    if bb:  # posição relativa ao sujeito, não ao canvas
        cx=(bb[0]+cx*(bb[2]-bb[0]))/w; cy=(bb[1]+cy*(bb[3]-bb[1]))/h
    camada = Image.new("RGBA",(w,h),(0,0,0,0)); d = ImageDraw.Draw(camada)
    import random; rng = random.Random(42)
    for i in range(int(26*intensidade)+6):
        ang = rng.uniform(0,6.28); dist = rng.uniform(0,0.09)*w
        x = cx*w+math.cos(ang)*dist; y = cy*h+math.sin(ang)*dist*1.4
        r = rng.uniform(0.004,0.02)*w*(1.2-intensidade*0.4)
        d.ellipse([x-r,y-r*1.6,x+r,y+r*1.6], fill=(122,22,34,int(200*intensidade)))
    # recorta a ferida pela silhueta do sujeito
    alfa = im.getchannel("A")
    ca = camada.getchannel("A")
    camada.putalpha(Image.composite(ca, Image.new("L",(w,h),0),
                                    alfa.point(lambda v: 255 if v>8 else 0)))
    out = im.copy(); out.alpha_composite(camada); return out

# ---------- gif ----------
PRESETS = {  # deslocamento/escala/rotação por quadro — micromovimento contínuo
 "idle":   lambda t: (0, -3*math.sin(t*6.28), 1+0.008*math.sin(t*6.28), 0.6*math.sin(t*6.28)),
 "andar":  lambda t: (4*math.sin(t*12.56), -abs(5*math.sin(t*12.56)), 1, 2.2*math.sin(t*12.56)),
 "atacar": lambda t: (13*math.sin(t*3.14), -4*math.sin(t*3.14), 1+0.03*math.sin(t*3.14), -7*math.sin(t*3.14)),
 "dano":   lambda t: (-14*math.sin(min(t*2,1)*3.14)-3*t, 2*math.sin(min(t*2,1)*3.14)+2*t, 1, 4*math.sin(min(t*2,1)*3.14)+1.5*t),
 "morte":  lambda t: (0, 30*t*t, 1-0.05*t, 0),
}
def animar(im, preset="idle", quadros=12, tamanho=384, regiao="peito"):
    base = normalizar(im, tamanho)
    frames = []
    for i in range(quadros):
        t = i/max(quadros-1,1) if preset in ("atacar","dano","morte") else i/quadros
        dx,dy,esc,rot = PRESETS[preset](t)
        f = base
        if esc != 1:
            nw,nh = round(tamanho*esc), round(tamanho*esc)
            f = f.resize((nw,nh), Image.LANCZOS)
            c = Image.new("RGBA",(tamanho,tamanho),(0,0,0,0))
            c.alpha_composite(f,((tamanho-nw)//2, tamanho-nh-int(tamanho*0.04)))
            f = c
        if rot: f = f.rotate(rot, resample=Image.BICUBIC, center=(tamanho/2,tamanho*0.92))
        if dx or dy:
            c = Image.new("RGBA",(tamanho,tamanho),(0,0,0,0))
            c.alpha_composite(f,(round(dx),round(dy))); f = c
        if preset == "dano" and t > 0.15: f = ferida(f, regiao, min(1,t*1.4))
        if preset == "morte":  # dissolve no fim
            a = f.getchannel("A").point(lambda v: int(v*(1-0.75*t))); f.putalpha(a)
        frames.append(f)
    return frames
def para_gif(frame, limiar=16):
    # GIF só tem transparência binária: alfa baixo vira índice transparente 255
    alfa = frame.getchannel("A")
    p = frame.convert("RGB").quantize(colors=191, method=Image.MEDIANCUT)
    p.paste(255, mask=alfa.point(lambda v: 255 if v < limiar else 0))
    return p
def salvar_gif(frames, p, duracao=83, loop=0):
    if not frames: erro("nenhum quadro para montar o GIF")
    faixa("duracao",duracao,20,655350)
    os.makedirs(os.path.dirname(os.path.abspath(p)), exist_ok=True)
    pal = [para_gif(f) for f in frames]
    kw=dict(save_all=True, append_images=pal[1:], duration=duracao,
            disposal=2, transparency=255, optimize=False)
    if loop is not None: kw["loop"]=loop
    pal[0].save(p, **kw)
    print(f"OK {p} {len(frames)} quadros {duracao}ms/quadro")

# ---------- operações tipo Photoshop (bruto programável) ----------
def mascara_cor(im, cor, tolerancia=60, inverter=False):
    """Máscara (L) dos pixels perto da cor — seleção por cor."""
    px = im.load(); m = Image.new("L", im.size, 0); mp = m.load()
    for y in range(im.height):
        for x in range(im.width):
            dentro = dist_cor(px[x,y], cor) <= tolerancia and px[x,y][3] > 8
            mp[x,y] = 255 if dentro != inverter else 0
    return m
def mascara_regiao(im, caixa, suave=8):
    """Máscara retangular com borda suave — seleção por região."""
    m = Image.new("L", im.size, 0)
    ImageDraw.Draw(m).rectangle(caixa, fill=255)
    return m.filter(ImageFilter.GaussianBlur(suave)) if suave else m
def aplicar_com_mascara(base, editada, mascara):
    return Image.composite(editada, base, mascara)
def sombra(im, desloc=(10,14), blur=12, opacidade=0.45):
    sil = Image.new("RGBA", im.size, (0,0,0,0))
    sil.putalpha(im.getchannel("A").point(lambda v: int(v*opacidade)))
    sil = sil.filter(ImageFilter.GaussianBlur(blur))
    base = Image.new("RGBA", im.size, (0,0,0,0))
    base.alpha_composite(sil, desloc); base.alpha_composite(im); return base
def contorno(im, cor=(255,255,255), espessura=3):
    a = im.getchannel("A")
    for _ in range(espessura): a = a.filter(ImageFilter.MaxFilter(3))
    camada = Image.new("RGBA", im.size, cor+(0,)); camada.putalpha(a)
    camada.alpha_composite(im); return camada
def degrade(tamanho, cor_topo, cor_base, alfa_topo=255, alfa_base=255):
    w,h = tamanho; im = Image.new("RGBA",(w,h)); px = im.load()
    for y in range(h):
        t = y/max(h-1,1)
        c = tuple(int(cor_topo[i]+(cor_base[i]-cor_topo[i])*t) for i in range(3))
        a = int(alfa_topo+(alfa_base-alfa_topo)*t)
        for x in range(w): px[x,y] = c+(a,)
    return im
def textura_ruido(im, forca=0.15, semente=7):
    import random; rng = random.Random(semente)
    ruido = Image.new("L", im.size)
    ruido.putdata([rng.randint(0,255) for _ in range(im.width*im.height)])
    ruido = ruido.filter(ImageFilter.GaussianBlur(1))
    alfa = im.getchannel("A"); rgb = im.convert("RGB")
    misturado = Image.blend(rgb, Image.merge("RGB",(ruido,ruido,ruido)), forca)
    out = misturado.convert("RGBA"); out.putalpha(alfa); return out
def liquify(im, centro=(0.5,0.5), raio=0.35, forca=18):
    """Deslocamento radial simples (inchar/encolher) ao redor do centro."""
    w,h = im.size; cx,cy = centro[0]*w, centro[1]*h; r = raio*max(w,h)
    px = im.load(); out = Image.new("RGBA",(w,h),(0,0,0,0)); op = out.load()
    for y in range(h):
        for x in range(w):
            dx,dy = x-cx,y-cy; d = math.hypot(dx,dy)
            if d < r and d > 0:
                f = 1 - forca/100*math.cos(d/r*math.pi/2)**2
                sx,sy = int(cx+dx*f), int(cy+dy*f)
            else:
                sx,sy = x,y
            if 0<=sx<w and 0<=sy<h: op[x,y] = px[sx,sy]
    return out
def parallax(camadas, tamanho=(1920,1080), deslocamento=0.0):
    """Compõe cenário em camadas (fundo→frente) com deslocamento por profundidade.
    camadas: lista de (imagem, profundidade 0..1, opacidade)."""
    w,h = tamanho; base = Image.new("RGBA",(w,h),(0,0,0,0))
    for im, prof, op in camadas:
        if im.getchannel("A").getextrema()[0]>=250 and len(camadas)>1:
            print("aviso: camada sem transparência pode ocultar as de trás",file=sys.stderr)
        esc = max(w/im.width, h/im.height)*(1.15+abs(deslocamento)*0.13)  # folga >= curso
        camada = im.resize((round(im.width*esc),round(im.height*esc)), Image.LANCZOS)
        if op < 1:
            camada.putalpha(camada.getchannel("A").point(lambda v:int(v*op)))
        x = (w-camada.width)//2 + round(deslocamento*prof*w*0.0625)
        y = h-camada.height
        base.alpha_composite(camada,(x,y))
    return base

# ---------- atlas ----------
def atlas(imagens, colunas=4, celula=384, ancora=(0.5,0.96)):
    if colunas<1 or celula<8: erro("--colunas >= 1 e --celula >= 8")
    nomes=[n for n,_ in imagens]
    if len(set(nomes))!=len(nomes): erro(f"nomes duplicados no atlas: {sorted({n for n in nomes if nomes.count(n)>1})}")
    if colunas*celula>8192 or math.ceil(len(imagens)/colunas)*celula>8192:
        print("aviso: folha passa de 8192px num lado; GPU mobile pode não aceitar",file=sys.stderr)
    linhas = math.ceil(len(imagens)/colunas)
    folha = Image.new("RGBA",(colunas*celula, linhas*celula),(0,0,0,0))
    meta = {"versao":2,"celula":celula,"ancora":ancora,"colunas":colunas,"sprites":{}}
    for i,(nome,im) in enumerate(imagens):
        x,y = (i%colunas)*celula, (i//colunas)*celula
        folha.alpha_composite(normalizar(im,celula),(x,y))
        meta["sprites"][nome] = {"indice":i,"x":x,"y":y,"w":celula,"h":celula,
                                 "ancora_px":[round(ancora[0]*celula),round(ancora[1]*celula)]}
    return folha, meta

# ---------- revisar ----------
def revisar(p, tipo="sprite", quadros_esperados=12, tamanho_esperado=384, rigido=False):
    """Incongruência automatizada. Retorna 0 (limpo/aviso), 1 (problema;
    ou aviso, se rigido) ou 2 (erro de leitura). Nunca levanta exceção:
    um arquivo corrompido não pode abortar o lote nem esconder os demais.

    tipo: sprite (transparência/bordas/canvas exigidos) | cenario/atlas/folha
    (opaco e full-bleed são legítimos; só vazio/quadros/duração contam).
    Alfa 'visível' é >=48, o mesmo corte que para_gif usa: abaixo disso o
    pixel some no GIF e quase some no jogo. Fumaça/sombra legítimas têm
    alfa suave mas cantos limpos e núcleo visível — é isso que se cobra,
    não a ausência de alfa suave."""
    import hashlib
    from PIL import ImageChops
    problemas, avisos = [], []
    try:
        im = Image.open(p)
        formato = im.format or "?"
        n = getattr(im, "n_frames", 1)
        animado = n > 1
        ext = os.path.splitext(p)[1].lower().lstrip(".")
        if ext and ext != formato.lower() and not (ext == "jpg" and formato == "JPEG"):
            avisos.append(f"extensão .{ext} mas conteúdo é {formato}")
        if formato not in ("PNG", "GIF", "WEBP") and tipo == "sprite":
            avisos.append(f"formato {formato} fora do fluxo PNG/GIF/WebP")
        if tipo == "sprite" and tamanho_esperado and im.size != (tamanho_esperado,) * 2:
            avisos.append(f"canvas {im.size[0]}x{im.size[1]} (padrão do sprite: "
                          f"{tamanho_esperado}x{tamanho_esperado})")
        if quadros_esperados and (animado or formato == "GIF"):
            if n == 1 and quadros_esperados > 1:
                problemas.append("1 quadro só — não anima (padrão do projeto: "
                                 f"{quadros_esperados})")
            elif n != quadros_esperados:
                avisos.append(f"{n} quadros (padrão do projeto: {quadros_esperados})")
        if formato == "GIF" and im.info.get("loop") is None:
            avisos.append("GIF sem loop (toca uma vez e para)")
        duracoes, caixas, hashes = [], [], []
        for i in range(n):
            im.seek(i)
            if animado or formato == "GIF":
                duracoes.append(im.info.get("duration") or 0)
            f = im.convert("RGBA")
            a = f.getchannel("A"); hist = a.histogram(); total = f.width * f.height
            transp, quase = hist[0] / total, sum(hist[1:16]) / total
            visivel = sum(hist[48:]) / total
            bb = a.point(lambda v: 255 if v >= 48 else 0).getbbox()
            caixas.append(bb)
            hashes.append(hashlib.md5(f.tobytes()).hexdigest())
            if bb is None:
                problemas.append(f"quadro {i}: vazio/invisível (nenhum pixel com alfa>=48)")
                continue
            if tipo != "sprite":
                continue
            if "A" not in im.getbands() and "transparency" not in im.info:
                problemas.append(f"quadro {i}: sem canal alfa ({im.mode}) — fundo não removido?")
            elif transp < 0.02:
                problemas.append(f"quadro {i}: quase sem transparência ({transp:.0%}) — fundo residual?")
            # alfa quase invisível: só avisa se domina o sujeito, não a fumaça
            if quase > 0.05 and quase / max(1 - transp, 1e-9) > 0.15:
                avisos.append(f"quadro {i}: {quase:.0%} do canvas com alfa 1-15 "
                              f"({quase/max(1-transp,1e-9):.0%} do não-transparente)")
            # bordas por lado e por faixa de alfa: topo/laterais visíveis =
            # clipping ou residual; base tolera sombra/pés até certo ponto;
            # véu fraco (9-47) em toda a borda = fundo residual fantasma,
            # mas fumaça/aura legítima só encosta fraco e parcial (aviso).
            px = a.load(); w, h = f.size
            lados = {"topo": [px[x, 0] for x in range(w)], "base": [px[x, h-1] for x in range(w)],
                     "esquerda": [px[0, y] for y in range(h)], "direita": [px[w-1, y] for y in range(h)]}
            frac = {lado: (sum(v >= 48 for v in vals) / len(vals),
                           sum(9 <= v < 48 for v in vals) / len(vals))
                    for lado, vals in lados.items()}
            cantos = [px[0, 0], px[w-1, 0], px[0, h-1], px[w-1, h-1]]
            lados_tocados = sum(1 for lado, (fv, _) in frac.items() if lado != "base" and fv > 0.02)
            for lado, (fv, ff) in frac.items():
                if lado == "base":
                    if fv > 0.50: problemas.append(f"quadro {i}: base {fv:.0%} visível — fundo residual ou clipping")
                    elif fv > 0.35: avisos.append(f"quadro {i}: base {fv:.0%} visível — conferir âncora/sombra/clipping")
                elif fv > 0.20 or (fv > 0.02 and (lados_tocados >= 2 or max(cantos) >= 48)):
                    problemas.append(f"quadro {i}: borda {lado} {fv:.0%} visível — sujeito cortado ou fundo residual")
                elif fv > 0.02:
                    # fumaça/sombra sangrando um lado só pode ser intenção
                    avisos.append(f"quadro {i}: borda {lado} {fv:.0%} visível — sangria intencional ou clipping?")
                if ff > 0.60:
                    problemas.append(f"quadro {i}: véu de alfa fraco em {ff:.0%} da borda {lado} — fundo residual fantasma?")
                elif ff > 0.10:
                    avisos.append(f"quadro {i}: alfa fraco em {ff:.0%} da borda {lado} (fumaça/aura ou véu residual)")
            if max(cantos) >= 48:
                problemas.append(f"quadro {i}: canto com alfa {max(cantos)} — fundo residual ou sujeito cortado")
            elif max(cantos) > 8:
                avisos.append(f"quadro {i}: canto com alfa {max(cantos)} (véu residual?)")
            prop = (bb[2]-bb[0]) / (bb[3]-bb[1])
            if prop > 3 or prop < 1/3:
                avisos.append(f"quadro {i}: proporção extrema {prop:.2f} (bbox visível)")
            if (bb[3]-bb[1]) < 0.10 * h or (bb[2]-bb[0]) < 0.05 * w:
                avisos.append(f"quadro {i}: sujeito ocupa só {bb[2]-bb[0]}x{bb[3]-bb[1]} do canvas — escala errada?")
            # franja chroma: verde/magenta saturado visível (aura verde legítima = só aviso)
            r, g, b, _ = f.split()
            for nome, masc in (("verde", ImageChops.subtract(g, ImageChops.lighter(r, b))),
                               ("magenta", ImageChops.subtract(ImageChops.darker(r, b), g))):
                m = ImageChops.multiply(masc.point(lambda v: 255 if v > 60 else 0),
                                        a.point(lambda v: 255 if v >= 48 else 0))
                frac = m.histogram()[255] / total
                if frac > 0.005:
                    avisos.append(f"quadro {i}: {frac:.1%} de {nome} saturado visível — franja chroma ou aura?")
            # chroma escondido sob alfa 0 vaza na filtragem/premultiplicação
            # (RGB comum sob alfa 0 é normal de editor: não avisar)
            for nome, masc in (("verde", ImageChops.subtract(g, ImageChops.lighter(r, b))),
                               ("magenta", ImageChops.subtract(ImageChops.darker(r, b), g))):
                m = ImageChops.multiply(masc.point(lambda v: 255 if v > 60 else 0),
                                        a.point(lambda v: 255 if v == 0 else 0))
                if m.histogram()[255] / total > 0.01:
                    avisos.append(f"quadro {i}: {nome} chroma escondido sob alfa 0 em "
                                  f"{m.histogram()[255]/total:.0%} do canvas (franja ao filtrar?)")
        if duracoes:
            if any(d == 0 for d in duracoes):
                avisos.append("quadro(s) sem duração")
            else:
                if min(duracoes) < 30 or max(duracoes) > 500:
                    avisos.append(f"duração por quadro fora do esperado: {sorted(set(duracoes))}ms")
                if max(duracoes) > 2 * min(duracoes):
                    avisos.append(f"durações irregulares: {duracoes}ms")
        if n > 1:
            dup = sum(1 for x, y in zip(hashes, hashes[1:]) if x == y)
            if dup == n - 1: problemas.append("todos os quadros idênticos — não anima")
            elif dup: avisos.append(f"{dup} quadro(s) duplicado(s) do anterior")
            alturas = [c[3]-c[1] for c in caixas if c]
            larguras = [c[2]-c[0] for c in caixas if c]
            if alturas and (max(alturas) > 1.35 * min(alturas) or max(larguras) > 1.35 * min(larguras)):
                avisos.append("bbox visível varia >35% entre quadros — proporção/escala não travada?")
        im.close()
    except Exception as e:  # corrompido/inexistente/diretório/truncado
        print(f"{p}: ERRO de leitura ({type(e).__name__}: {e})")
        return 2
    def agrupar(itens):  # mesmo achado em 12 quadros = 1 linha com contagem
        grupos = {}
        for x in itens:
            chave = x.split(": ", 1)[1] if x.startswith("quadro ") else x
            grupos.setdefault(chave, []).append(x)
        return [v[0] if len(v) == 1 else f"{len(v)} quadros: {k}" for k, v in grupos.items()]
    print(f"{p}: {formato} {im.size[0]}x{im.size[1]} {n} quadro(s)")
    for x in agrupar(problemas): print("  PROBLEMA:", x)
    for x in agrupar(avisos): print("  aviso:", x)
    if not problemas and not avisos: print("  limpo ✓")
    if problemas or (rigido and avisos): return 1
    return 0

# ---------- CLI ----------
def main():
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("fundo"); s.add_argument("entrada"); s.add_argument("saida")
    s.add_argument("--cor"); s.add_argument("--tolerancia",type=int,default=40)
    s.add_argument("--modo",choices=["flood","chroma"],default="flood")
    s.add_argument("--halo",type=int,default=2); s.add_argument("--forcar",action="store_true",help="remover mesmo se já transparente")
    s = sub.add_parser("folha"); s.add_argument("entrada"); s.add_argument("pasta")
    s.add_argument("--grade",default="2x2"); s.add_argument("--nomes")
    s.add_argument("--tamanho",type=int,default=384)
    s = sub.add_parser("transformar"); s.add_argument("entrada"); s.add_argument("saida")
    s.add_argument("--tamanho",type=int); s.add_argument("--normalizar",type=int)
    s.add_argument("--espelhar",action="store_true"); s.add_argument("--rotacionar",type=float)
    s.add_argument("--cortar")
    s = sub.add_parser("compor"); s.add_argument("base"); s.add_argument("saida")
    s.add_argument("--sobre"); s.add_argument("--opacidade",type=float,default=1.0)
    s.add_argument("--aura"); s.add_argument("--ferida"); s.add_argument("--intensidade",type=float,default=0.8)
    s = sub.add_parser("cor"); s.add_argument("entrada"); s.add_argument("saida")
    s.add_argument("--brilho",type=float,default=1); s.add_argument("--contraste",type=float,default=1)
    s.add_argument("--saturacao",type=float,default=1); s.add_argument("--matiz",type=float,default=0)
    s.add_argument("--temperatura",type=float,default=0); s.add_argument("--paleta",type=int)
    s = sub.add_parser("gif"); s.add_argument("entrada"); s.add_argument("saida")
    s.add_argument("--preset",choices=list(PRESETS)); s.add_argument("--quadros",type=int,default=12)
    s.add_argument("--duracao",type=int,default=83); s.add_argument("--regiao",default="peito")
    s.add_argument("--extrair",action="store_true"); s.add_argument("--loop",type=int,help="0=infinito; omitido: idle/andar infinito, resto 1 vez")
    s = sub.add_parser("atlas"); s.add_argument("saida"); s.add_argument("imagens",nargs="+")
    s.add_argument("--colunas",type=int,default=4); s.add_argument("--celula",type=int,default=384)
    s = sub.add_parser("efeitos"); s.add_argument("entrada"); s.add_argument("saida")
    s.add_argument("--blur",type=float); s.add_argument("--sharpen",type=float)
    s.add_argument("--sombra",action="store_true"); s.add_argument("--contorno")
    s.add_argument("--glow"); s.add_argument("--ruido",type=float)
    s.add_argument("--liquify",type=float); s.add_argument("--mascara-cor")
    s.add_argument("--mascara-regiao"); s.add_argument("--degrade")
    s = sub.add_parser("parallax"); s.add_argument("saida"); s.add_argument("camadas",nargs="+")
    s.add_argument("--deslocamento",type=float,default=0.0)
    s.add_argument("--tamanho",default="1920x1080")
    s = sub.add_parser("revisar", help="incongruência automatizada (lote/CI)",
        description="Revisa transparência/fundo residual, bordas, alfa quase invisível, "
                    "proporção, canvas e quadros. Exit: 0 limpo/aviso, 1 problema, 2 erro de leitura.",
        epilog="Ex.: estudio.py revisar sprite.png movimento.gif | "
               "estudio.py revisar --rigido --tipo sprite lote/*.png | "
               "estudio.py revisar --tipo cenario cenario.png")
    s.add_argument("arquivos",nargs="+",help="PNG/GIF/WebP (formato lido do conteúdo)")
    s.add_argument("--tipo",choices=["sprite","cenario","atlas","folha"],default="sprite",
                   help="cenario/atlas/folha: opaco/full-bleed legítimo")
    s.add_argument("--quadros",type=int,default=12,help="quadros esperados em animação (0 desliga)")
    s.add_argument("--tamanho",type=int,default=384,help="canvas quadrado esperado do sprite (0 desliga)")
    s.add_argument("--rigido",action="store_true",help="aviso também sai com código 1 (CI)")
    a = ap.parse_args()

    if a.cmd == "fundo":
        guarda_saida(a.entrada,a.saida); faixa("tolerancia",a.tolerancia,0,441); faixa("halo",a.halo,0,16)
        cor = parse_cor(a.cor) if a.cor else None
        salvar(remover_fundo(abrir(a.entrada),cor,a.tolerancia,a.modo,a.halo,a.forcar), a.saida)
    elif a.cmd == "folha":
        im = abrir(a.entrada)
        try: cols,rows = (int(x) for x in a.grade.lower().split("x"))
        except ValueError: erro(f"--grade inválida: {a.grade} (formato COLUNASxLINHAS, ex.: 2x2)")
        if cols<1 or rows<1 or cols>im.width or rows>im.height: erro("--grade fora do tamanho da imagem")
        nomes = [n.strip() for n in a.nomes.split(",")] if a.nomes else [f"sujeito-{i+1}" for i in range(cols*rows)]
        if len(nomes)!=cols*rows: erro(f"--nomes tem {len(nomes)} nomes para {cols*rows} células")
        if len(set(nomes))!=len(nomes): erro("nomes duplicados na folha")
        for n in nomes:
            if not n or "/" in n or ".." in n or n.lower().endswith(".png"): erro(f"nome inválido: {n!r} (sem caminho nem extensão)")
        xs=[round(i*im.width/cols) for i in range(cols+1)]; ys=[round(i*im.height/rows) for i in range(rows+1)]
        for i,nome in enumerate(nomes):
            cel = im.crop((xs[i%cols],ys[i//cols],xs[i%cols+1],ys[i//cols+1]))
            if not bbox_alfa(cel): print(f"aviso: célula {nome} vazia",file=sys.stderr)
            salvar(normalizar(cel,a.tamanho), os.path.join(a.pasta,nome+".png"))
    elif a.cmd == "transformar":
        guarda_saida(a.entrada,a.saida)
        if a.normalizar and a.tamanho: erro("--normalizar e --tamanho são mutuamente exclusivos")
        if a.tamanho is not None and a.tamanho<1: erro("--tamanho deve ser >= 1")
        if a.rotacionar is not None: faixa("rotacionar",a.rotacionar,-3600,3600)
        im = abrir(a.entrada)
        if a.cortar:
            try: x,y,w,h = (int(v) for v in a.cortar.split(","))
            except ValueError: erro("--cortar formato: x,y,largura,altura")
            if w<1 or h<1: erro("--cortar largura/altura devem ser >= 1")
            im = im.crop((x,y,x+w,y+h))
        if a.espelhar: im = ImageOps.mirror(im)
        if a.rotacionar: im = im.rotate(a.rotacionar, resample=Image.BICUBIC, expand=True)
        if a.normalizar: im = normalizar(im,a.normalizar)
        elif a.tamanho:
            esc = a.tamanho/max(im.size)
            im = im.resize((max(1,round(im.width*esc)),max(1,round(im.height*esc))), Image.LANCZOS)
        salvar(im, a.saida)
    elif a.cmd == "compor":
        guarda_saida(a.base,a.saida); faixa("opacidade",a.opacidade,0,1)
        if not (a.aura or a.sobre or a.ferida): erro("compor sem --aura/--sobre/--ferida só copia a base")
        if a.opacidade!=1 and not a.sobre: erro("--opacidade exige --sobre")
        im = abrir(a.base)
        if a.aura:
            im = aura(im,parse_cor(a.aura,"aura"))
        if a.sobre:
            cima = abrir(a.sobre)
            if cima.size!=im.size:
                print(f"aviso: camada {cima.size} != base {im.size}; contendo sem deformar",file=sys.stderr)
                esc=min(im.width/cima.width,im.height/cima.height)
                cima=cima.resize((max(1,round(cima.width*esc)),max(1,round(cima.height*esc))),Image.LANCZOS)
                tmp=Image.new("RGBA",im.size,(0,0,0,0)); tmp.alpha_composite(cima,((im.width-cima.width)//2,im.height-cima.height)); cima=tmp
            if a.opacidade < 1:
                cima.putalpha(cima.getchannel("A").point(lambda v:int(v*a.opacidade)))
            im.alpha_composite(cima)
        if a.ferida: im = ferida(im, a.ferida, a.intensidade)
        salvar(im, a.saida)
    elif a.cmd == "cor":
        guarda_saida(a.entrada,a.saida)
        for nome,v in (("brilho",a.brilho),("contraste",a.contraste),("saturacao",a.saturacao)): faixa(nome,v,0,4)
        faixa("matiz",a.matiz,-1,1); faixa("temperatura",a.temperatura,-2,2)
        if a.paleta is not None:
            faixa("paleta",a.paleta,2,256)
            if a.paleta<8: print("aviso: paleta < 8 cores destrói o sprite",file=sys.stderr)
        im = ajustar_cor(abrir(a.entrada),a.brilho,a.contraste,a.saturacao,a.matiz,a.temperatura)
        if a.paleta: im = paleta(im,a.paleta)
        salvar(im, a.saida)
    elif a.cmd == "gif":
        loop = a.loop if a.loop is not None else (0 if a.preset in ("idle","andar",None) else None)
        if a.extrair:
            if a.preset: erro("--extrair não combina com --preset")
            try: im = Image.open(a.entrada)
            except Exception as e: erro(f"não consegui abrir {a.entrada}: {e}")
            if getattr(im,"n_frames",1)<2: erro("arquivo não é animado; nada para extrair")
            for i in range(im.n_frames):
                im.seek(i); salvar(im.convert("RGBA"), os.path.join(a.saida,f"frame-{i:03d}.png"))
        elif a.preset:
            if os.path.isdir(a.entrada): erro("--preset espera uma imagem, não pasta")
            if a.quadros<2: erro("--quadros deve ser >= 2")
            salvar_gif(animar(abrir(a.entrada),a.preset,a.quadros,regiao=a.regiao), a.saida, a.duracao, loop)
        else:  # pasta de frames -> gif
            if not os.path.isdir(a.entrada): erro("sem --preset, a entrada deve ser pasta de frames")
            import re as _re
            arquivos = sorted((os.path.join(a.entrada,f) for f in os.listdir(a.entrada)
                              if f.lower().endswith((".png",".webp"))),
                              key=lambda p:[int(t) if t.isdigit() else t for t in _re.split(r"(\d+)",os.path.basename(p))])
            if not arquivos: erro("pasta sem frames .png/.webp")
            frames=[abrir(f) for f in arquivos]
            if len({f.size for f in frames})>1: erro("frames com tamanhos diferentes")
            if len(frames)!=12: print(f"aviso: {len(frames)} frames (padrão do projeto: 12)",file=sys.stderr)
            salvar_gif(frames, a.saida, a.duracao, loop)
    elif a.cmd == "atlas":
        imagens = [(os.path.splitext(os.path.basename(p))[0], abrir(p)) for p in a.imagens]
        folha, meta = atlas(imagens, a.colunas, a.celula)
        salvar(folha, a.saida)
        sidecar = os.path.splitext(a.saida)[0]+".json"
        with open(sidecar,"w",encoding="utf-8") as f: json.dump(meta,f,ensure_ascii=False,indent=2)
        print("OK", sidecar)
    elif a.cmd == "efeitos":
        guarda_saida(a.entrada,a.saida)
        if a.blur is not None: faixa("blur",a.blur,0,64)
        if a.sharpen is not None: faixa("sharpen",a.sharpen,0,3)
        if a.ruido is not None: faixa("ruido",a.ruido,0,1)
        if a.liquify is not None: faixa("liquify",a.liquify,-90,90)
        if not any([a.blur,a.sharpen,a.sombra,a.contorno,a.glow,a.ruido,a.liquify,a.degrade]): erro("efeitos sem nenhum efeito só copia a entrada")
        if (a.mascara_cor or a.mascara_regiao) and (a.sombra or a.contorno or a.glow or a.degrade):
            print("aviso: máscara limita blur/sharpen/ruído/liquify; sombra/contorno/glow/degradê aplicam na imagem toda",file=sys.stderr)
        im = abrir(a.entrada); editada = im
        if a.blur: editada = editada.filter(ImageFilter.GaussianBlur(a.blur))
        if a.sharpen:
            alfa = editada.getchannel("A")
            editada = editada.convert("RGB").filter(
                ImageFilter.UnsharpMask(radius=2, percent=int(a.sharpen*100))).convert("RGBA")
            editada.putalpha(alfa)
        if a.ruido: editada = textura_ruido(editada, a.ruido)
        if a.liquify: editada = liquify(editada, forca=a.liquify)
        if a.mascara_cor:
            cor = parse_cor(a.mascara_cor,"mascara-cor")
            editada = aplicar_com_mascara(im, editada, mascara_cor(im, cor))
        if a.mascara_regiao:
            try: caixa = tuple(int(x) for x in a.mascara_regiao.split(","))
            except ValueError: erro("--mascara-regiao formato: x0,y0,x1,y1")
            if len(caixa)!=4: erro("--mascara-regiao formato: x0,y0,x1,y1")
            editada = aplicar_com_mascara(im, editada, mascara_regiao(im, caixa))
        im = editada
        if a.degrade:
            topo,base_c = a.degrade.split(":")
            ct = parse_cor(topo,"degrade"); cb = parse_cor(base_c,"degrade")
            fundo = degrade(im.size, ct, cb); fundo.alpha_composite(im); im = fundo
        if a.sombra: im = sombra(im)
        if a.contorno: im = contorno(im, parse_cor(a.contorno,"contorno"))
        if a.glow: im = aura(im, parse_cor(a.glow,"glow"), raio=24, forca=0.9)
        salvar(im, a.saida)
    elif a.cmd == "parallax":
        camadas = []
        n = len(a.camadas)
        for i,p in enumerate(a.camadas):
            prof = i/max(n-1,1)  # fundo 0 → frente 1
            camadas.append((abrir(p), prof, 1.0))
        faixa("deslocamento",a.deslocamento,-4,4)
        try: tam = tuple(int(x) for x in a.tamanho.lower().split("x"))
        except ValueError: erro("--tamanho formato: LARGURAxALTURA")
        if len(tam)!=2 or tam[0]<16 or tam[1]<16 or tam[0]>8192 or tam[1]>8192: erro("--tamanho fora de 16..8192")
        if a.saida in a.camadas: erro("saída sobrescreveria uma camada de entrada")
        if len(a.camadas)==1: print("aviso: 1 camada ignora deslocamento",file=sys.stderr)
        salvar(parallax(camadas, tam, a.deslocamento), a.saida)
    elif a.cmd == "revisar":
        codigos = [revisar(p, a.tipo, a.quadros, a.tamanho, a.rigido) for p in a.arquivos]
        print(f"resumo: {len(codigos)} arquivo(s), {codigos.count(0)} ok, "
              f"{codigos.count(1)} com problema, {codigos.count(2)} ilegível(is)")
        sys.exit(max(codigos))

if __name__ == "__main__":
    main()
