# Toy Story 2 Revived

*[Read in English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![La casa di Andy, disegnata a 1920x1440](docs/screenshot.png)

**Toy Story 2: Buzz Lightyear alla riscossa** (1999, Traveller's Tales / Activision) per PC, funzionante su
Windows 10 e 11 da una cartella, in italiano e in inglese. Il gioco era fatto per DirectDraw e Direct3D 6 su Windows
95/98 e si installava dal CD, con i percorsi nel registro. Su Windows 11 si ferma con "Unable to enumerate a suitable device".
Questo progetto gli dà un nuovo `ddraw.dll`, scritto da zero, che disegna il gioco con Direct3D 11 alla risoluzione
del monitor e lo fa partire senza installazione, senza CD e senza registro.

Gli eseguibili originali dei due dischi (inglese del 29-10-1999, italiano del 16-02-2000) non sono modificati: la
correzione è una DLL accanto a loro, un piccolo launcher per la lingua e un file di impostazioni.

## Giocare

Serve il disco originale per PC, italiano o inglese (o entrambi, per avere le due lingue): il CD, una copia dei suoi
file o un'immagine del disco (`.iso`, oppure `.bin`/`.img`/`.mdf` grezzi). Il gioco non è incluso.

1. Scarica `ToyStory2-Revived.zip` dalla pagina [Releases](../../releases) ed estrailo.
2. Avvia `Toy Story 2\ToyStory2.exe`. La prima volta fai clic su **Da un'immagine del disco...** o **Dal CD o da una
   cartella...** e scegli il tuo disco: il launcher copia il gioco nella cartella (circa 600 MB per disco, un minuto
   o meno). Ripeti con l'altro disco per aggiungere la sua lingua.
3. Scegli la lingua.

Non serve installare nulla e non viene scritto niente nel registro o fuori dalla cartella. Il gioco va in una
finestra senza bordi a schermo intero, grande quanto il monitor. I salvataggi e le impostazioni del gioco stanno in
`save\it` e `save\en`, una cartella per lingua.

## Cosa corregge

- **Grafica.** `ddraw.dll` implementa quello che il gioco usa di DirectDraw 4 e Direct3D 6 sopra Direct3D 11, compresa
  la pipeline dei vertici di Direct3D 6 (vertex buffer, `ProcessVertices` con trasformazione, luci e clipping).
  Resta un renderer software di riserva.
- **Alta risoluzione.** Il 3D è disegnato alla grandezza che ha sullo schermo (1920x1440 su un monitor 1440p); menu,
  filmati e HUD sono ingranditi nitidi.
- **Nessuna installazione.** Il gioco leggeva dal registro le cartelle dei dati e del CD e controllava il CD: la
  nostra DLL risponde da sé a quelle letture e le indirizza alla cartella. Filmati, musica e dati di ogni lingua
  vengono dalla cartella.
- **Finestra della modalità video.** A ogni avvio il gioco chiedeva scheda 3D e risoluzione in una finestrella
  illeggibile sui monitor di oggi. Viene saltata; la risoluzione si sceglie nell'ini (`resolution=ask` la mostra).
- **Velocità.** Il gioco cronometrava i fotogrammi con `Sleep(1)`, che su Windows 10 e 11 dura fino a 15,6 ms:
  girava al rallentatore. La sua attesa è sostituita da una precisa.
- **Distanza di visuale.** Il gioco disegnava oggetti e pezzi di scenario solo fino a 3500-12000 unità (la sua
  impostazione di dettaglio), molto prima della nebbia a 48000, e le monete solo entro 6656: le cose spuntavano dal
  nulla. Ora sono disegnate fino alla nebbia, le monete (senza nebbia) fino a dove la nebbia comincia
  (`draw_distance`).
- **Salvataggi.** Il gioco scriveva salvataggi, impostazioni e log degli errori accanto all'eseguibile; ora ogni
  lingua ha la sua cartella `save`.
- **Schermi larghi (facoltativo).** `widescreen=1` riempie col 3D tutta la larghezza dei monitor 16:9 e 21:9.

## Impostazioni

`ToyStory2Revived.ini`, accanto al gioco. Le opzioni del gioco (comandi, suoni, musica) restano nei suoi menu.

| Sezione | Chiave | Valori (il primo è il default) | Effetto |
| --- | --- | --- | --- |
| `[display]` | `mode` | `fullscreen`, `window` | fullscreen è una finestra senza bordi grande quanto il monitor |
| `[display]` | `topmost` | `1`, `0` | tiene la finestra del gioco sopra le altre |
| `[display]` | `filter` | `sharp`, `smooth` | ingrandimento delle immagini 2D (menu, filmati, HUD) |
| `[display]` | `integer_scale` | `0`, `1` | ingrandisce le immagini 2D solo per numeri interi |
| `[display]` | `render_scale` | `0`, `1`..`8` | risoluzione del 3D: 0 = la più alta che lo schermo permette, 1 = quella del gioco, n = n volte |
| `[display]` | `renderer` | `gpu`, `cpu` | Direct3D 11, o il renderer software se la scheda video dà problemi |
| `[display]` | `fill_cracks` | `1`, `0` | chiude le sottili fessure fra i poligoni che si vedono ad alta risoluzione |
| `[display]` | `widescreen` | `0`, `1` | 4:3 con le bande nere, o il 3D su tutta la larghezza degli schermi larghi |
| `[game]` | `resolution` | `640x480`, `800x600`, `1024x768`, `1280x960`, `1600x1200`, `ask` | la risoluzione del gioco; `ask` mostra la sua finestra della modalità video |
| `[game]` | `draw_distance` | `48000`, `0` | fin dove si disegnano oggetti e scenario; `0` = i limiti del gioco |
| `[mouse]` | `capture` | `auto`, `on`, `off` | tiene il cursore nel gioco (auto = solo a schermo intero) |
| `[keys]` | `TastoGioco=TuoTasto, ...` | es. `Space=Enter` | tasti fisici in più per un tasto del gioco (nomi come `Left`, `LCtrl`, `Numpad5`, `A`) |
| `[launcher]` | `language` | `ask`, `en`, `it` | mostra la scelta della lingua, o avvia sempre quella lingua |
| `[debug]` | `log` | `1`, `0`, `2` | `ddraw_log.txt`: 0 niente, 1 i problemi, 2 tutto |

## Compilare

Servono 7-Zip e Visual Studio 2022 con C++.

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
```

Esegue `build.bat` (la DLL e il launcher) e scrive `dist\Toy Story 2\` e `dist\ToyStory2-Revived.zip`, che
contengono solo i file del port.

Per lo sviluppo (serve anche Python 3), `python tools\build.py` crea `game\` da entrambe le immagini dei dischi,
lette direttamente dalle ISO: mettile in `iso\en\ToyStory2.iso` (655.325.184 byte, MD5
`5b1ab2835aeb31025a74aa1b75f2bc55`) e `iso\it\ToyStory2.iso` (624.023.552 byte, MD5
`8298bf386c241ddaa241ecc03d59d51f`), oppure passa `--en` / `--it`. `build.bat` poi ci copia la DLL e il launcher.

| Percorso | Contenuto |
| --- | --- |
| `wrapper\src\` | i sorgenti di `ddraw.dll` (C): DirectDraw, Direct3D, i renderer GPU e software |
| `wrapper\src\game.c` | ciò che è specifico del gioco: registro, percorsi, salvataggi, finestra della modalità video |
| `wrapper\ToyStory2Revived.ini` | le impostazioni di default |
| `launcher\` | `ToyStory2.exe`, la scelta della lingua; `disc.c` copia il gioco dal disco del giocatore (immagine o cartella) |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` e `deskrun.c` (test su un desktop nascosto), `contact.py`, `fn.py`, `findsig.py`, `disasm.py`, `ghidra\` |
| `NOTES.md` | come funzionano il gioco e il port, e le scoperte dietro ogni correzione (in inglese) |

## Test

`tools\run_test.ps1` avvia il gioco su un desktop nascosto e senza audio, così non copre lo schermo e non prende il
focus, gli manda tasti programmati e stampa il log; i fotogrammi salvati vanno in `game\shots` (`tools\contact.py`
ne fa un provino):

```
powershell -ExecutionPolicy Bypass -File tools/run_test.ps1 -Lang it -Seconds 66 -ShotsEvery 4 -Keys "22:Esc 26:Esc 30:Space 35:Space 40:Space 45:Space 50:Space 55:Space 58:Up+2500"
```

Le variabili d'ambiente lette da `ddraw.dll` sono elencate nel [README inglese](README.md#testing).

## Licenza

Il codice di questo repository è sotto [licenza MIT](LICENSE). Toy Story 2 e i suoi dati appartengono ai rispettivi
titolari dei diritti. È un progetto amatoriale, non affiliato né approvato da Disney, Pixar, Activision o Traveller's
Tales.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
