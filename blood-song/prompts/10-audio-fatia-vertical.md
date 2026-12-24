## Prompt 10 — Áudio da fatia vertical sobre o Audio2D


- **ID:** `10-audio` · **Marco:** 2 Fatia vertical · **Dono:** programação + áudio
- **Estado:** pronto · **Depende de:** 07 aceito (pode rodar após 08/09, na ordem da fila) · **Substitui:** parte de áudio dispersa nas Tarefas Godot

### 1. Objetivo
A fatia vertical soar de forma funcional e legível — BGM por contexto e
SFX de combate/telegrafia — sobre o sistema de áudio real do motor, com
volumes configuráveis e placeholders claramente marcados.

### 2. Contexto mínimo
- Motor (dossiê): `Audio2D` com fila SPSC lock-free de 64 vozes, WAV
  16/24/32-bit, 5 SFX procedurais, `BgmStreamer` com Ogg Vorbis
  (`UMBRA_HAS_OGG=1`) e BGM barroca gótica procedural, backends ALSA
  (Linux), WinMM (Windows) e `NullCapture`. Confirmar no código: como a
  camada de jogo dispara SFX/BGM, limites de vozes, formatos aceitos,
  comportamento sem dispositivo de áudio (headless/CI não pode travar).
- A BGM procedural e os SFX procedurais do motor são **placeholder de
  engenharia**, não a trilha/identidade sonora aprovada do Blood Song:
  podem ser usados como provisório identificado, nunca declarados como
  áudio final. Arquivos finais entram depois como `.wav` (SFX) e `.ogg`
  (BGM) de caminho/nome estáveis, sem mudar código.
- Legibilidade manda: telegrafia sonora acompanha a visual (mín. 0,45 s;
  pesados ≥ 0,75 s), feixe de cura do Druida, inflar do Sapo, rosno do
  Lobo, marca do Vulto e invocação do Guardião precisam de sinal sonoro
  distinguível; mixagem não pode mascarar telegrafia.

### 3. Entradas
- Inventário (00: `audio`), eventos de combate/inimigos/chefe (04/06/09),
  configurações/save (07).
- Entregável 05 (narrativa/áudio) apenas como intenção; nenhum arquivo de
  áudio final é pressuposto neste prompt.

### 4. O que produzir
1. Serviço de áudio da camada de jogo sobre o `Audio2D` real: tocar SFX
   por evento (golpes do Libras, acerto, esquiva, Slots, Ultimate, dano,
   morte, checkpoint, coleta), SFX de inimigos/chefe com telegrafia,
   BGM por contexto (menu, Estágio 1, Guardião) com transição sem corte
   seco audível, volumes separados música/SFX/UI persistidos nas
   configurações do save.
2. Kit placeholder identificado: SFX/BGM procedurais do motor ou `.wav`/
   `.ogg` provisórios gerados, em pastas de conteúdo em português sem
   acentos (`assets/audio/…` ou o caminho confirmado), com lista
   placeholder × final esperado no relatório.
3. Comportamento seguro sem áudio: headless, CI e máquina sem dispositivo
   rodam sem travar e sem erro fatal (backend nulo/`NullCapture` se for o
   caminho real).
4. Checks novos do que for lógica: disparo de SFX não estoura o limite de
   vozes sob rajada de eventos, troca de BGM por contexto, volume 0
   silencia o barramento certo, ausência de dispositivo não derruba o
   laço. (Qualidade sonora não é check: é playtest.)

### 5. O que não fazer
- Não declarar placeholder como trilha/SFX final, não embutir arquivo de
  áudio de terceiro sem licença registrada, não mudar telegrafia visual
  para caber no som.
- Não criar sistema de áudio paralelo ao do motor; gap de API é reportado
  com proposta mínima antes de estender.

### 6. Critérios de aceite (verificáveis)
- [ ] Jogando fases de teste/1/10, BGM troca por contexto e SFX de
      combate e telegrafias disparam nos eventos certos; volumes
      configuráveis persistem entre sessões.
- [ ] Headless/CI sem dispositivo de áudio roda sem travar (evidência).
- [ ] Build `release` limpo; ctest verde ≥ 7.625, checks novos nomeados.
- [ ] Lista placeholder × final entregue; nenhum áudio final prometido.

### 7. Como reportar o resultado
Mapa eventos × sons, arquivos, backend testado em cada plataforma
disponível, comandos/resultados, checks novos, gaps e desvios.

---

