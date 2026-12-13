# PSP Stream – Stardew Valley de pe telefon, jucat pe PSP

Telefonul rulează jocul și îți trimite imaginea pe PSP prin hotspot. Butoanele PSP-ului ajung înapoi în telefon ca un controller obișnuit. Telefonul poate sta în buzunar.

Proiectul are două aplicații:

- `psp/` – aplicația pentru PSP (homebrew, merge pe 6.60 PRO).
- `android/` – aplicația pentru telefon.

Nu trebuie să instalezi nimic pe laptop. GitHub compilează ambele aplicații gratuit și îți dă fișierele gata de instalat.

---

## Pasul A – Compilarea pe GitHub (o singură dată, ~10 minute)

1. Fă-ți cont gratuit pe **github.com**.
2. Apasă **+** (dreapta sus) → **New repository**. Nume: `pspstream`. Alege **Public**, ca să poți descărca ușor de pe telefon. Apasă **Create repository**.
3. Pe pagina nouă, apasă linkul **uploading an existing file**.
4. Pe laptopul cu Windows, dezarhivează arhiva primită. Intră în folderul dezarhivat, selectează **tot** (Ctrl+A, inclusiv folderul `.github`) și trage totul în pagina GitHub.
5. Jos apasă **Commit changes**.
6. Mergi la fila **Actions**. Compilarea pornește singură și durează 5–8 minute.
   - Bifă verde = gata.
   - X roșu = apasă pe el, fă o poză la eroare și trimite-mi-o.
7. Înapoi pe pagina principală, în dreapta, la **Releases**, deschide ultima versiune (`PSP Stream 1`). Acolo găsești:
   - `PSPStream-PSP.zip` – pentru PSP,
   - `PSPStream.apk` – pentru telefon.

Dacă îți trimit o versiune nouă, încarci fișierele schimbate tot prin **Add file → Upload files**, iar GitHub face automat o versiune nouă.

---

## Pasul B – Instalarea pe PSP

1. Descarcă `PSPStream-PSP.zip` pe laptop și dezarhivează-l. Obții folderul `PSPStream`.
2. Pe PSP: **Settings → USB Connection** și conectează cablul la laptop.
3. Copiază folderul `PSPStream` în `PSP/GAME/` de pe Memory Stick. În `PSP/GAME/PSPStream/` trebuie să fie direct cele două fișiere: `EBOOT.PBP` și `pspstream_app.prx`.
4. Ieși din modul USB. Aplicația apare în **Game → Memory Stick → PSP Stream**.

---

## Pasul C – Instalarea pe telefon

1. **Shizuku** (pentru butoane): instalează aplicația „Shizuku” din Magazin Play.
2. **Opțiuni pentru dezvoltatori:** Setări → Despre telefon → apasă de 7 ori pe **Număr versiune**.
3. **Pornește Shizuku:** cât timp telefonul e conectat la Wi-Fi-ul de acasă, deschide Shizuku și urmează pașii de la **Pornire prin depanare wireless**. Asocierea se face o singură dată.
   - După fiecare **repornire a telefonului**, trebuie să pornești din nou Shizuku (din aplicație, durează câteva secunde).
   - După ce a pornit, Shizuku rămâne activ și când treci pe hotspot.
4. **PSP Stream:** deschide pe telefon pagina de Releases, descarcă `PSPStream.apk` și deschide-l.
   - Permite instalarea din browser.
   - Dacă Play Protect avertizează, alege **Mai multe detalii → Instalează oricum**.
5. Deschide **PSP Stream** și fă o singură dată:
   - **1. Permite accesul Shizuku** → Permite.
   - **2. Permite afișarea peste alte aplicații** → activează comutatorul.
   - Dacă e gri („setare restricționată”): Setări → Aplicații → PSP Stream → meniul ⋮ → **Permite setările restricționate**, apoi încearcă din nou.

---

## Pasul D – Joaca

1. Pornește **hotspotul** telefonului: fără parolă (Niciuna), 2,4 GHz. PSP-ul are deja conexiunea salvată.
2. Pe telefon, în PSP Stream:
   - **Ecran 16:9** (recomandat): jocul va umple tot ecranul PSP-ului. Pornește-l **înainte** să deschizi Stardew.
3. Deschide **Stardew Valley**, apoi revino în PSP Stream.
4. Apasă **Pornește transmisia** → **Permite accesul la o aplicație** → **Stardew Valley**. Așa la PSP ajunge doar jocul, fără notificări sau alte aplicații.
5. Pe PSP pornește **PSP Stream**.
   - **Prima dată** îți cere **codul de 6 cifre** afișat sus în aplicația de pe telefon. Îl introduci cu săgețile (SUS/JOS schimbă cifra, STÂNGA/DREAPTA mută) și **X**. PSP-ul îl ține minte.
6. Întoarce-te în Stardew. Imaginea apare pe PSP și te joci cu butoanele lui.
7. **Mod buzunar:** când vrei să pui telefonul în buzunar, trage în jos notificările și apasă **„Mod buzunar”** la PSP Stream. Ecranul devine negru și ignoră atingerile; **„Ecran normal”** îl readuce (revine și singur când PSP-ul se deconectează).

8. **Mod controller:** pe PSP apasă **SELECT**, apoi ține **SELECT + START** o secundă. Ecranul PSP-ului devine negru și te joci pe ecranul telefonului cu butoanele PSP-ului (dacă era pornit modul buzunar, telefonul se reaprinde singur). Încă o dată SELECT + START o secundă și revii la imagine pe PSP. Ca să stingi lumina PSP-ului, ține apăsat butonul lui de ecran (dacă modelul permite).

**Mai puțin lag:**
- Pe PSP: Settings → Power Save Settings → **WLAN Power Save → Off**.
- Calitatea se reglează **automat**, ca fiecare imagine să rămână mică (~12 KB); setarea **Calitate imagine** e limita maximă.
- **Mărime imagine → Redusă** arată mai clar la aceeași viteză (se aplică la următoarea pornire a transmisiei).
- Pe PSP, **L + R + SELECT** arată viteza: imagini pe secundă, KB/s, cât durează decodarea (hardware sau software) și rețeaua.
- PSP-ul încearcă singur decodarea hardware (Media Engine). La prima imagine o compară cu decodarea proprie și o folosește doar dacă iese corect.

**Butoane:**

| PSP | Controller (stil Xbox) |
|---|---|
| X | A |
| O | B |
| Pătrat | X |
| Triunghi | Y |
| L / R | LB / RB |
| SELECT + L / SELECT + R | LT / RT |
| START | Start |
| SELECT (apăsat scurt) | Back |
| Stick analog | stick stânga |
| Săgeți | D-pad |

Stardew îți arată singur ce face fiecare buton de controller.

Pe PSP, **L + R + SELECT** afișează viteza (imagini pe secundă). **HOME** închide aplicația.

**Când termini:** oprește din notificare („Oprește”), apoi în aplicație apasă din nou **Ecran 16:9** ca să revii la ecranul normal.

---

## Pe tabletă: PSP-ul doar ca controller

Jocul rămâne pe ecranul tabletei, iar PSP-ul trimite doar butoanele. Nu se înregistrează ecranul.

1. Pe tabletă instalează **PSP Stream** (fișierul `PSPStream.apk` din Releases), **Shizuku** din Magazin Play și Stardew Valley.
2. **Shizuku** (o dată după fiecare repornire a tabletei):
   - Setări → Despre tabletă → apasă de 7 ori pe **Număr versiune**.
   - Conectează tableta la un Wi-Fi (cel de acasă sau hotspotul telefonului); depanarea wireless merge doar așa.
   - În Shizuku: **Pornire prin depanare wireless**, apoi asociere, la fel ca pe telefon.
3. Pornește **hotspotul tabletei**: 2,4 GHz, fără parolă.
4. În PSP Stream: **Doar controller** trebuie să fie pornit (pe tabletă e pornit de la început). Apasă **Pornește controllerul** și permite Shizuku.
5. Pe PSP: Settings → Network Settings → conexiune nouă la hotspotul tabletei. Apoi pornește PSP Stream, alege conexiunea și scrie codul (doar prima dată).
6. PSP-ul arată „Mod controller” și se întunecă singur. Deschide Stardew pe tabletă și joacă-te.

**Același cod pe telefon și tabletă:** pe tabletă apasă **Folosește codul de pe alt dispozitiv** și scrie codul din aplicația de pe telefon. Așa PSP-ul nu ți-l mai cere când schimbi între ele.

## Dacă ceva nu merge

| Problema | Ce faci |
|---|---|
| PSP-ul rămâne la „Astept aplicatia…” | Pe telefon apasă „Pornește transmisia”. Verifică dacă „IP-ul telefonului” de pe PSP apare și în „Adresa telefonului” din aplicație. |
| Imaginea e sacadată | În aplicație: **Calitate imagine → mică**. Ține PSP-ul aproape de telefon. |
| Butoanele nu merg | În aplicație, linia „Butoane” spune de ce. De obicei Shizuku nu rulează (după repornire): pornește-l din nou. Apoi repornește Stardew. |
| Ecranul telefonului a rămas mic, cu benzi negre | Deschide PSP Stream și apasă **Ecran 16:9** ca să revii la normal. |
| Eroare la compilare pe GitHub | Fă o poză la eroarea din fila Actions și trimite-mi-o. |

Bateria se consumă mai repede: hotspotul, ecranul pornit și transmisia lucrează în același timp.

---

## Siguranță

- Aplicația nu cere acces la contacte, SMS-uri, poze, fișiere, locație sau conturi și nu trimite nimic pe internet.
- Doar PSP-ul care știe **codul de 6 cifre** primește imaginea și poate trimite butoane. Codul nu circulă prin aer; PSP-ul doar dovedește că îl știe.
- După 5 coduri greșite într-un minut, telefonul refuză pe toată lumea timp de un minut.
- Conexiunile venite prin Wi-Fi-ul de acasă sau prin datele mobile sunt refuzate; acceptă doar hotspotul.
- Butoanele sunt acceptate doar de la PSP-ul asociat, cu o cheie nouă la fiecare conectare.
- Hotspotul fără parolă nu e criptat, așa că alege la transmisie doar **Stardew Valley**, nu tot ecranul, și pornește hotspotul doar cât te joci.
- Dacă vrei să schimbi codul, apasă **Cod nou** în aplicație; pe PSP apeși **SELECT** pe ecranul de așteptare și îl introduci pe cel nou.
- Instalează `PSPStream.apk` doar din pagina ta de Releases.
