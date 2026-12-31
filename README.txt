NvTray (neinstaluje se)
Vyzaduje Windows 11 26H2 nebo novejsi a grafickou kartu NVIDIA.
ARM64 verze NENI VYZKOUSENA (autor nema zarizeni). Teplota CPU na ni jde jen z teplotnich zon Windows (pokud je pocitac
hlasi), prikon CPU chybi. Stahovany ffmpeg je x64 a bezi pres emulaci.

1. Rozbal do slozky, kam jde zapisovat (ne Program Files).
2. Nahravani a screenshoty potrebuji ffmpeg.exe (s gfxcapture, av1_nvenc a libaom). NvTray ho hleda v [paths] ffmpeg=
   v NvTray.ini (soubor nebo slozka), pak vedle sebe a nakonec v PATH. Kdyz ho nenajde, nabidne stazeni z gyan.dev.
   Novou verzi hlida spolu s aktualizacemi; prepisuje jen kopii vedle NvTray.exe a jen po potvrzeni.
3. Spust NvTray.exe, ikona je v trayi (klik levym i pravym).

Smooth Motion a RTX Dynamic Vibrance: menu -> Pridat aplikaci, u kazde se pak zapina zvlast (intenzita a sytost).
Barvy monitoru: menu -> Nastaveni -> Barvy monitoru (RGB 8 nebo 10 bit).

Nahravani: Alt+F9 (start i stop) nebo PrtScr > video. Videa jsou v systemove slozce Videa, chyby v ffmpeg.log (vznikne, jen kdyz nejaka je).
(nejdriv odpocet 3-2-1, prvni 3 vteriny se z videa odrezavaji)
Behem nahravani sviti nad hrou cerveny indikator REC (ve videu videt neni).
Nahrava vychozi zvukove zarizeni, mikrofon se zapina zvlast (viz nize).

Nepovinne v NvTray.ini:
[rec]
monitor=0        ; cislo monitoru
preset=p1        ; NVENC p1 (nejrychlejsi) az p7
fps=60
cq=30            ; nizsi = lepsi kvalita a vetsi soubor
sound=all        ; all = vsechen zvuk, game = jen zvuk hry
audio_offset=-0.27  ; posun zvuku pri nahravani (s); zaporny = zvuk driv
                    ; okamzity zaznam ma vlastni: [replay] audio_offset=-0.40

Statistiky: menu -> Statistiky nebo Alt+R (potrebne opravneni nastavi dialog po spusteni;
od pristiho prihlaseni uz bez spravce). Zobrazuje se jen u programu ze seznamu,
v okne bez okraju / borderless. Velikost pisma: [overlay] size=36 v NvTray.ini.

Co se ukazuje (FPS, GPU, CPU): menu -> Statistiky.
Teplota a spotreba CPU: Intel nebo AMD Ryzen s nainstalovanym ovladacem PawnIO (https://pawnio.eu). Moduly IntelMSR a AMDFamily17
(PawnIO.Modules, LGPL) jsou soucasti exe.

Automaticky OC: menu -> Nastaveni -> Automaticky OC. Ovladac otestuje kartu (zhruba 10 minut) a pretaktuje grafiku
i pameti, Zrusit test zastavi. Vysledek si drzi ovladac i po restartu, odskrtnutim se vrati puvodni stav. Po
preinstalaci ovladace muze fajfka zustat, i kdyz pretaktovani uz neplati - pak odskrtni a spust test znovu.
Pri 95 C po dobu 10 s se test ukonci.

Limity grafiky: menu -> Nastaveni -> Maximalni limity grafiky (ve vychozim stavu zapnuto, [gpu] maxlimits=1). Nastavi prikon,
teplotu a napeti na maximum, ktere hlasi karta, po spusteni, po probuzeni a po zmene ovladace. Vyssi limity = vetsi spotreba
a teplo. Odskrtnutim se vrati vychozi hodnoty (i kdyz je predtim menil jiny program). Nedokumentovane funkce NVAPI.

Pomocnik: Windows zkratku obycejnemu programu nepreda, kdyz je aktivni okno spravce (napr. Spravce uloh). NvTray si proto
nastavi pomocnika se zvysenymi pravy, ktery zkratky chyta, cte teplotu CPU a nastavuje limity grafiky. Je to jeden soubor
C:\ProgramData\NvTray\NvTrayHelper.exe a uloha NvTrayHelper, bezi jen dokud bezi NvTray. Odebrani: smazat oboji.
Po odmitnuti dialogu ho vratis smazanim sekce [setup] v NvTray.ini.

Okamzity zaznam: zapina se v menu -> Snimky a zaznam, Alt+F10 ulozi posledni 1/5/10 min. Drzi se v RAM
(strop v ini: [replay] max_mb=4096). Po dobu bezneho nahravani je pozastaveny a pak zacina od nuly.
Spousteni s Windows: menu -> Nastaveni. Po presunuti slozky zaskrtni znovu.
Jazyk: podle Windows (cestina, slovenstina, nemcina, polstina, jinak anglictina), nebo [general] language= en/cs/sk/de/pl.
Zvuk jen ze hry: Snimky a zaznam > Nahravany zvuk (nebo [rec] sound=game). Kdyz zadna hra nebezi, nahrava se vsechen zvuk.
Aktualizace: NvTray se po spusteni a pak po 6 h pta GitHubu na novou verzi (https://github.com/x-rated/NvTray/releases),
stazeni je rucni. Vypnuti: [update] check=0.

Mimo hry (rozpoznani viz screenshot) overlay ukazuje jen udaje o GPU a CPU (Alt+R ho schova).

Nazvy souboru: NvTray_datum_cas, ve hre NvTray_Jmeno hry_datum_cas.
Po ulozeni videa nebo screenshotu otevre klik na oznameni ulozeny soubor. Behem hry se misto oznameni Windows
ukaze jen male "Ulozeno" (ve videu neni) a upozorneni na novy ovladac pocka, az hru opustis.
Snimky a zaznam > Kopirovat do schranky: screenshoty (Alt+F1, vychozi zapnuto) a videa (soubor, vychozi vypnuto). PrtScr kopiruje vzdy.
Mikrofon (Snimky a zaznam > Mikrofon, vychozi vypnuto): vychozi zaznamove zarizeni Windows, bud smichany se zvukem hry,
nebo jako druha zvukova stopa v temze MP4 (prehravace obvykle hraji jen prvni, druha je pro strih).
Plati pro nahravani i okamzity zaznam. Hlasitost: [rec] mic_volume=3.0 v NvTray.ini (vetsi = hlasitejsi).
Oznameni: kvuli ikonce v hlavicce si NvTray zapisuje nazev a ikonku do registru
(HKCU\Software\Classes\AppUserModelId\NvTray) a do %LOCALAPPDATA%\NvTray\notify.png. Lze kdykoliv smazat.
Zpozdeny snimek: v nabidce oblasti v liste PrtScr vyber Za 3 / 5 / 10 s; po odpoctu se lista otevre znovu.
Behem odpoctu dalsi PrtScr otevre listu hned.

Alt+F1 = screenshot do slozky Obrazky (AVIF). Hry (ze seznamu, nebo celoobrazovkove a rychle vykreslujici): 4:2:0, mensi soubor; aplikace: 4:4:4, temer bezztratove.
Jemne doladeni v NvTray.ini: [shot] game_crf=32, app_crf=4 (mensi = lepsi). Vyzaduje ffmpeg.exe s libaom.
PrtScr = lista: snimek (obdelnik, volny tvar, okno, obrazovka) do schranky, text z obrazku (OCR Windows), video oblasti/okna/obrazovky (stop Alt+F9).
Snimek okna ma pruhledne zaoblene rohy (PNG ve schrance) vcetne otevrenych nabidek; programy bez pruhlednosti dostanou bile rohy.
Snimky a zaznam > Overlay na snimcich a videich: vychozi vypnuto.

Klavesove zkratky: NvTray.ini, sekce [keys] (record, replay, fps, screenshot, snip).
Zapis napr. Ctrl+Shift+F5, Alt+S, Win+PrtScr; prazdna hodnota zkratku vypne. Zmeny v ini se projevi do par vterin po ulozeni.
Klavesy: A-Z a 0-9 (jen s Ctrl, Alt nebo Win), F1-F24, PrtScr, Pause, ScrollLock, Insert, Delete, Home, End, PageUp, PageDown, Space.

Slozky: NvTray.ini, sekce [paths], radky pictures= a videos= (napr. videos=D:\Nahravky). Predvyplni se systemove slozky;
%Pictures% a %Videos% = aktualni systemove slozky (i po presunuti);
funguji i promenne Windows (%USERPROFILE% apod.).
