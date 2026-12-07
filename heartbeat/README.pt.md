# HeartScope: frequência cardíaca por ultrassom (sem contato)

> [English](README.md) · [עברית](README.he.md)

> **Protótipo de hackathon. Não é um aparelho médico.** Até agora só foi testado com sinais
> simulados no computador (Linux). Ainda não foi testado num Mac de verdade, com som de verdade,
> nem comparado com um oxímetro em pessoas. Não use para decidir nada sobre um paciente.

O programa mede os batimentos do coração **sem encostar na pessoa**. O alto-falante do Mac toca um
som agudo e constante (16 000 Hz por padrão, o alto-falante do MacBook enfraquece muito acima de 16 kHz), o som bate no peito e volta para o
microfone, e o programa mede o quanto o peito se mexe a cada batimento (uns 0,1 a 0,5 mm).
Não precisa de parede nem de nada parecido: o paciente fica a 20–40 cm do computador.

Ele se baseia na abordagem 3 do projeto (`approaches/03-vitals`, respiração por rastreamento de
fase), mas foi especializado para o coração.


> **App com janela:** com o Qt instalado (`brew install qt`), `cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)" && cmake --build build -j` também cria `build/HeartScope.app`, com as mesmas configurações e leituras deste guia (em inglês) e um modo **Simulate**. Veja o README em inglês.

---

## 1. Como funciona (física do ensino médio)

**Onda e comprimento de onda.** O som é uma onda. Com velocidade v = 343 m/s e frequência
f = 18 000 Hz, o comprimento de onda é λ = v / f ≈ 19 mm.

**Fase.** O som que volta do peito chega um pouquinho atrasado. Se o peito anda uma distância x
para frente, o caminho de ida e volta encurta 2x, e a onda que volta fica "adiantada" de uma
fração 2x/λ de uma onda inteira. Em ângulo (fase):

    Δφ = 4π · x / λ

Para o coração, x ≈ 0,2 mm, então Δφ ≈ 4π · 0,2 / 19 ≈ 0,13 rad (uns 7,5°). É pouco, mas dá para
medir. Com um som grave de 1 500 Hz (λ ≈ 23 cm) seriam só 0,01 rad, doze vezes menos: é por isso
que usamos som agudo (quase ultrassom) e o paciente perto.

**Separar o peito do resto.** O microfone recebe o som direto do alto-falante e os ecos de
paredes e móveis, que não mudam, mais o eco do peito, que muda. O programa transforma o som num
"ponteiro" (número complexo, I/Q). As partes paradas são uma seta fixa, e o eco do peito é uma
seta menor que gira para lá e para cá. A ponta descreve um arco de círculo. O programa ajusta um
círculo a esses pontos, e o ângulo em volta do centro é exatamente Δφ, que vira milímetros de
movimento do peito pela fórmula acima.

**Relógios diferentes.** Se o microfone e o alto-falante são aparelhos diferentes (iPhone e Mac),
os relógios deles diferem em algumas partes por milhão (ppm). Isso faz o ponteiro inteiro girar
devagar. O programa mede esse giro (aparece como `drift ... ppm`) e o desfaz.

**Respiração atrapalha.** Respirar mexe o peito uns 4 mm, vinte vezes mais que o coração, e não é
uma senoide perfeita, então tem "harmônicos" (múltiplos da frequência) que caem na faixa do
coração. O programa encontra a frequência da respiração, ajusta respiração + 5 harmônicos e
subtrai. Depois usa a velocidade do peito (a derivada), que realça o "tranco" curto de cada
batimento e diminui o movimento lento da respiração.

**Duas medidas que precisam concordar.**
1. *Espectro:* qual frequência entre 45 e 180 por minuto (0,75–3 Hz) tem mais energia, somando
   também os harmônicos 2 e 3 (um batimento é um pulso curto, então tem harmônicos).
2. *Autocorrelação:* de quanto em quanto tempo o formato do pulso se repete.

Se as duas concordam (diferença de até 6 bpm), o sinal está forte (SNR) e regular, a leitura é
**GOOD** (boa). Se o sinal é mais fraco mas elas ainda concordam, é **weak** (fraca). Senão, o programa
mostra `---` em vez de inventar um número.

---

## 2. Do que você precisa

* Um Mac com macOS (MacBook serve: tem alto-falante e microfone).
* Opcional: iPhone como microfone via Continuidade (veja o passo 4.3).
* Um lugar silencioso, sem ventilador nem ar-condicionado soprando no paciente.
* Para conferir: um oxímetro de dedo, ou alguém contando o pulso no pulso por 30 s × 2.

---

## 3. Instalar e compilar (uma vez)

Abra o Terminal no Mac:

```sh
xcode-select --install          # ferramentas de compilação da Apple (só na primeira vez)
brew install cmake              # se não tiver o Homebrew: https://brew.sh
git clone https://github.com/memememestar/sonar.git
cd sonar/heartbeat
cmake -S . -B build
cmake --build build -j
ctest --test-dir build          # roda os testes simulados; deve dizer "100% tests passed"
```

Não precisa de Qt: esta versão é um programa de terminal.

Primeiro teste, sem som nenhum (paciente simulado):

```sh
./build/heartbeat --demo demo.wav --bpm 80
./build/heartbeat --file demo.wav
```

No fim deve aparecer `final result: 80 beats per minute (good reading)`.

---

## 4. Configurar

### 4.1 Permissão do microfone

Na primeira vez que rodar ao vivo, o macOS pergunta se o Terminal pode usar o microfone: clique
em **Permitir**. Se já negou: *Ajustes do Sistema → Privacidade e Segurança → Microfone →* ligue
o **Terminal**.

### 4.2 Escolher microfone e alto-falante

```sh
./build/heartbeat --list
```

Mostra uma lista numerada, por exemplo:

```
Microphones:
  0: MacBook Air Microphone  (default)
  1: iPhone Microphone
Speakers:
  0: MacBook Air Speakers  (default)
```

A saída do programa é em inglês. Use os números com `--mic N` e `--spk N`. **Comece com o microfone e os alto-falantes do próprio
Mac**: um relógio só, sem processamento de voz no meio.

### 4.3 iPhone como microfone (opcional)

Com o iPhone e o Mac na mesma conta Apple, Wi-Fi e Bluetooth ligados, o iPhone aparece como
microfone no `--list` (Continuidade). Atenção: o iPhone pode filtrar sons agudos ou tratar o som
como chamada de voz. Se com o iPhone o `dBFS` ficar muito baixo (menos de −60) ou a leitura nunca
aparecer, volte para o microfone do Mac. Isso **ainda não foi testado**.

### 4.4 Volume

* Volume do Mac em uns 50–70 %. O programa toca com `--amp 0.2` (20 % da escala) por padrão.
* 18 000 Hz quase ninguém adulto ouve, mas **crianças, jovens e animais podem ouvir** e achar
  irritante. Nunca coloque o ouvido colado no alto-falante. Se alguém reclamar, abaixe o `--amp`.
* Se o computador não toca bem 18 kHz, teste `--tones 17000,17500`.

### 4.5 Posição do paciente

* Paciente **deitado ou sentado encostado**, parado, roupa fina (casaco grosso abafa o eco).
* Mac numa mesa firme, tela/alto-falantes virados para o peito, **20 a 40 cm** de distância.
  Mais longe o eco enfraquece muito.
* Ninguém andando ou falando perto; nada se mexendo entre o Mac e o peito.

---

## 5. Usar

```sh
./build/heartbeat                      # microfone e alto-falante padrão
./build/heartbeat --mic 0 --spk 0      # escolhendo pelos números do --list
./build/heartbeat --seconds 60 --csv medida.csv --record medida.wav
```

1. Posicione o paciente e rode o comando. Ctrl-C para parar.
2. Nos primeiros 10 s aparece `collecting data`: fique parado.
3. A partir daí, uma linha por segundo. A primeira leitura boa costuma aparecer com 15–20 s.
4. **Para a melhor leitura: peça para o paciente segurar a respiração por uns 15 s** (se ele
   puder). O programa funciona respirando também, mas segurando fica mais fácil.
5. Confira com o oxímetro ao mesmo tempo e anote os dois números.

### Como ler a linha

```
t= 34.0s  ♥  80.4 bpm  [GOOD]  ▅▅▆▅▆▅▆▅▇▅▅▅  | SNR 19.7 dB  regularity 0.73  (spectrum 80.7 / autocorr 80.1)  breathing 15.0/min  | tone 18500 Hz -26.0 dBFS drift 20.00 ppm
```

| Campo | Significado |
|---|---|
| `♥ 80.4 bpm` | frequência cardíaca (média das duas medidas); `---` = sem leitura confiável |
| `[GOOD]` / `[weak]` / `[no reading]` | qualidade. "fraco" = confira com o oxímetro |
| `▅▅▆▅…` | o pulso dos últimos 6 s (velocidade do peito na faixa do coração) |
| `SNR` | quanto o pico do coração se destaca do ruído, em dB. BOM precisa de ≥ 14 dB |
| `regularity` | 0 a 1, quanto os batimentos se repetem igual. BOM precisa de ≥ 0,4 |
| `spectrum / autocorr` | as duas medidas independentes; precisam concordar |
| `breathing` | respirações por minuto vistas ao mesmo tempo (`?` = não detectada) |
| `tone` | qual dos dois tons deu o sinal mais limpo |
| `dBFS` | volume do tom no microfone. Abaixo de −60: aumente o volume ou aproxime |
| `drift` | diferença dos relógios em ppm. Mac sozinho ≈ 0; com iPhone, alguns ppm |
| `MOTION` | o paciente se mexeu; espere uns segundos parado |

Se aparecer `tip: hold your breath…`, o programa está vendo a respiração mas não o coração.

### Analisar uma gravação depois

`--record medida.wav` salva o microfone (canal esquerdo) e o som tocado (canal direito). Depois:

```sh
./build/heartbeat --file medida.wav --csv medida.csv
```

### Todas as opções

| Opção | Padrão | O que faz |
|---|---|---|
| `--list` | | lista microfones e alto-falantes |
| `--mic N`, `--spk N` | padrão do sistema | escolhe os aparelhos |
| `--tones f1,f2` | `16000,16500` | frequências tocadas (1 a 4, separadas por múltiplos de 50 Hz) |
| `--amp A` | `0.2` | volume do tom (0 a 1) |
| `--window S` | `20` | segundos analisados por leitura (10–60). Mais = mais estável, mais lento para reagir |
| `--seconds S` | sem limite | para depois de S segundos |
| `--record f.wav` | | grava para analisar depois |
| `--csv f.csv` | | uma linha por leitura (para planilha) |
| `--file f.wav` | | analisa uma gravação |
| `--demo f.wav` | | cria um paciente simulado: `--bpm 72 --breath 15 --depth 4 --hold --heart-mm 0.2 --echo-db -20 --drift 0 --noise 0.002 --empty` |

---

## 6. O que foi testado (e o que não foi)

**Testado, só em simulação** (`ctest`, 20 verificações, Linux): um paciente simulado com
batimentos em forma de pulso, variação de 3 % entre batimentos, respiração, ruído e diferença de
relógio:

| Caso simulado | Resultado |
|---|---|
| 50, 60, 72, 85, 100, 120, 150 bpm respirando normalmente, drift 30 ppm | correto (erro ≤ 1,5 bpm), BOM |
| Respiração segurada | correto, BOM |
| Coração em 75 bpm = 5× a respiração (15/min) | correto |
| Movimento do coração 0,1 mm (metade do normal) | correto (fraco) |
| Eco do peito 25 dB abaixo do som direto | correto (fraco) |
| Eco 30 dB abaixo, ou ruído 10× maior | **sem leitura** (limite do método), nunca um número errado |
| 12 casos aleatórios (45–170 bpm, respiração 10–21/min e 2–6 mm, drift 0–40 ppm) | 12 de 12 corretos |
| Ninguém na frente / só respiração sem coração | nunca inventou um batimento (24 de 24) |

**Não testado ainda:** Mac de verdade, alto-falante e microfone de verdade, iPhone pela
Continuidade, pessoas de verdade, comparação com oxímetro, arritmias, crianças, pacientes obesos ou
com roupa grossa. A simulação é otimista: na vida real há ruído, reflexos que mudam e pessoas que
se mexem.

### Próximo passo sugerido (teste real, 30 min)

1. Mac sozinho, ninguém na frente, 2 min: deve ficar em `no reading` o tempo todo.
2. Uma pessoa a 30 cm, segurando a respiração 15 s, com oxímetro no dedo: anote os dois valores,
   5 vezes.
3. Igual, respirando normalmente.
4. Igual, a 50 cm.
5. Repita com o iPhone como microfone.

Grave tudo com `--record` e `--csv`, assim dá para melhorar o programa depois com dados reais.

---

## 7. Arquivos

| Arquivo | O que é |
|---|---|
| `core/hb_heart.c/.h` | o algoritmo (C puro, sem Qt e sem áudio): demodulação, drift, círculo, respiração, espectro, autocorrelação, simulador |
| `cli/heartbeat.c` | o programa de terminal |
| `tests/test_heart.c` | os testes simulados |

Usa sem modificar `mac/core` (FFT, WAV, miniaudio) e `approaches/03-vitals/core` (gerador de tons e
áudio ao vivo).
