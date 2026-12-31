# Anleitung

Diese Anleitung führt vom ausgepackten Gerät bis zur Musik. Rechne für die Einrichtung mit etwa einer halben Stunde.

- [Was du brauchst](#was-du-brauchst)
- [1. Zugang in Home Assistant anlegen](#1-zugang-in-home-assistant-anlegen)
- [2. Gerät anschließen](#2-gerät-anschließen)
- [3. Originalfirmware sichern](#3-originalfirmware-sichern-empfohlen)
- [4. Firmware schreiben](#4-firmware-schreiben)
- [5. Einrichten](#5-einrichten)
- [6. Dashboard anlegen](#6-dashboard-anlegen)
- [7. Bedienung](#7-bedienung)
- [8. Musik mit Music Assistant](#8-musik-mit-music-assistant)
- [9. Einstellungen am Knopf](#9-einstellungen-am-knopf)
- [10. Updates über WLAN](#10-updates-über-wlan)
- [Wenn etwas nicht stimmt](#wenn-etwas-nicht-stimmt)
- [Sicherheit](#sicherheit)

## Was du brauchst

- Ein **Waveshare ESP32-S3-Knob-Touch-LCD-1.8**. Andere Geräte und Displays funktionieren nicht ohne Anpassung.
- Ein USB-C-Datenkabel und einen PC mit Chrome oder Edge.
- **Home Assistant** im selben Netzwerk und ein WLAN mit 2,4 GHz.
- Für Musik zusätzlich **Music Assistant 2.11** oder neuer und einen Verstärker oder Aktivboxen mit 3,5-mm-Eingang.

Die Bilder in dieser Anleitung stammen aus dem Simulator und zeigen erfundene Geräte.

## 1. Zugang in Home Assistant anlegen

1. Lege unter **Einstellungen > Personen > Benutzer** einen neuen Benutzer an, zum Beispiel „Knopf“. Lass **Administrator** ausgeschaltet.
2. Melde dich in einem privaten Browserfenster als dieser Benutzer an.
3. Öffne sein Profil (unten links), dann **Sicherheit > Langlebige Zugriffstoken > Token erstellen**. Kopiere den Token, er wird nur einmal angezeigt.

Wenn du den Token dort löschst, ist der Knopf sofort ausgesperrt.

## 2. Gerät anschließen

Im Gerät stecken zwei Chips, und die Drehung des USB-C-Steckers bestimmt, welchen der PC sieht. Wir brauchen den **ESP32-S3**.

1. Schalte das Gerät ein und verbinde es per USB-C-Datenkabel mit dem PC.
2. Öffne https://espressif.github.io/esptool-js/ in Chrome oder Edge.
3. Klicke im Bereich „Program“ auf **Connect** und wähle den Anschluss des Geräts.
4. Lies in der Ausgabe nach, welcher Chip gefunden wurde. Steht dort **nicht ESP32-S3**, trenne die Verbindung, drehe den USB-C-Stecker um und verbinde neu. **Schreibe nichts auf den anderen Chip.**

## 3. Originalfirmware sichern (empfohlen)

Damit kommst du jederzeit zur Demo von Waveshare zurück. Das geht nicht im Browser, sondern mit Python in der Eingabeaufforderung. Schließe vorher die Verbindung im Browser und ersetze COM5 durch deinen Anschluss (steht im Geräte-Manager).

    pip install esptool
    python -m esptool --chip esp32s3 --port COM5 read-flash 0 0x1000000 original.bin

Zurückspielen:

    python -m esptool --chip esp32s3 --port COM5 write-flash 0 original.bin

## 4. Firmware schreiben

1. Verbinde dich im Browser wieder und prüfe, dass **ESP32-S3** dasteht.
2. Trage als Flash-Adresse **0x0** ein. Vorgegeben ist 0x1000, das wäre falsch.
3. Lade [`knopf-v12-komplett-0x0.bin`](firmware/knopf-v12-komplett-0x0.bin) herunter, wähle die Datei aus und klicke auf **Program**.
4. Schalte das Gerät danach einmal aus und wieder ein.

### Gerät startet ständig neu

Meist lag die Update-Datei an der falschen Adresse. Der fest eingebaute Startcode des Chips bleibt davon unberührt.

1. Schreibe `knopf-v12-komplett-0x0.bin` an **0x0**, wie oben beschrieben.
2. Klappt das Verbinden nicht, ziehe das USB-Kabel ab, halte die **BOOT**-Taste gedrückt, stecke das Kabel wieder ein und lass nach einer Sekunde los. Verbinde dann neu.
3. Richte WLAN und Token neu ein (Schritt 5). Den alten Token kannst du nicht mehr anzeigen: Erstelle einen neuen und lösche den alten.

## 5. Einrichten

![Einrichtung, Kopplungscode für Music Assistant und Update-Seite](docs/bilder/einrichtung.png)

1. Das Display zeigt „Einrichtung“ mit einem WLAN-Namen und einem Passwort. Verbinde Handy oder PC mit diesem WLAN.
2. Öffne http://192.168.4.1 und trage ein: dein WLAN (2,4 GHz), die Adresse von Home Assistant, zum Beispiel `http://192.168.1.10:8123`, und den Token. Mit `https://` muss das Zertifikat öffentlich gültig sein, selbst ausgestellte lehnt der Knopf ab.
3. Nach dem Speichern startet der Knopf neu und verbindet sich.

**Später ändern:** Am Knopf unter **Einstellungen > WLAN einrichten**.

## 6. Dashboard anlegen

1. Öffne in Home Assistant **Einstellungen > Dashboards > Dashboard hinzufügen** und beginne mit einem leeren Dashboard, zum Beispiel „Knopf“. Lass „Nur Administrator“ ausgeschaltet, sonst sieht der Knopf es nicht.
2. Öffne das Dashboard, dann den Stift oben rechts, das Dreipunkt-Menü und den **Raw-Konfigurationseditor**. Füge den Inhalt von [`examples/dashboard.yaml`](examples/dashboard.yaml) ein, ersetze die Entitäten durch deine eigenen und speichere.
3. Wähle das Dashboard am Knopf aus. Ab dann übernimmt er jede gespeicherte Änderung von selbst.

Du kannst das Dashboard natürlich auch von Hand zusammenklicken. So wird daraus die Oberfläche:

| Im Dashboard | Auf dem Knopf |
| --- | --- |
| Ansicht mit Titel und Symbol | App, höchstens 12. Der Knopf nimmt das passendste seiner eigenen Symbole |
| Karte mit Entität, zum Beispiel „Kachel“ | Gerät, insgesamt höchstens 160 |
| Name der Karte | Name auf dem Knopf, sonst gilt der Name der Entität |
| Name mit Ausrufezeichen am Ende, zum Beispiel „Pumpe!“ | Gerät schaltet erst nach „Nochmal tippen“ |

**Unterstützt:** Rollos, Markisen, Lichter, Schalter, Ventilatoren (nur an und aus), Klima, Sensoren, Skripte, Szenen, Tasten, Schlösser und Media-Player (höchstens 16). Andere Karten werden übersprungen.

**Farblichter** wie WLED erkennt der Knopf daran, was Home Assistant über das Licht meldet. Du musst nichts einstellen. Eine Karte mit Ausrufezeichen oder Rückfrage bekommt kein Farbrad.

**Markisen** erkennt der Knopf am Gerätetyp oder am Wort „Markise“ in ID oder Name. Er zeigt an, wie weit sie ausgefahren sind.

**Gruppen** wie „Alle Rollos“ legst du unter **Einstellungen > Geräte & Dienste > Helfer > Gruppe** an und fügst sie als Karte hinzu.

**Rückfrage:** Schlösser, Garagentore und Schalter, deren ID nach Tor oder Zaun klingt, verlangen immer „Nochmal tippen“. Auch das Ausschalten der Heizung fragt nach.

**Mehrere Knöpfe:** Jeder merkt sich sein eigenes Dashboard. Wechseln kannst du unter **Einstellungen > Dashboard wählen**.

## 7. Bedienung

![App-Menü, Rollo, Lichter, Markise, Heizung, Geräteliste und Solar](docs/bilder/geraete.png)

Eine Karte ist zuerst nur zum Ansehen da. Der Ring ist schmal, und nichts schaltet. **Tippen aktiviert sie:** Der Ring wird breit, und um die Mitte erscheint ein orangefarbener Kreis.

![Links nur zum Ansehen, rechts aktiviert](docs/bilder/aktivieren.png)

| Geste | Karte nicht aktiviert | Karte aktiviert |
| --- | --- | --- |
| Drehen | voriges oder nächstes Gerät | einstellen |
| Tippen | aktivieren, ein fahrendes Rollo hält sofort an | schalten, Fahrt starten oder stoppen |
| Seitlich wischen | voriges oder nächstes Gerät | ebenso, die Karte ist danach nicht mehr aktiviert |
| Halten | Liste aller Geräte der App | ebenso |
| Nach unten wischen | App-Menü, dort ganz am Ende die Einstellungen | ebenso |

Acht Sekunden nach der letzten Bedienung wird die Karte von selbst wieder frei. Bei Skripten, Schlössern und Schaltern mit Rückfrage blättert der Ring immer, weil es dort nichts einzustellen gibt.

![Farbrad: Helligkeit, Farbwahl, gedimmt und aus](docs/bilder/farbrad.png)

**Farbrad:** Aktiviere die Karte und tippe auf das Rad, um eine Farbe zu wählen. Innen liegt Weiß, außen sind die Farben kräftig. Danach kannst du die Farbe mit dem Finger ziehen oder mit dem Ring fein einstellen. Nach sechs Sekunden oder einem Tippen in die Mitte dimmt der Ring wieder.

![Taste für Effekte, Effektliste und laufender Effekt](docs/bilder/effekte.png)

**Effekte:** Kann das Licht Effekte, erscheint unten eine Taste mit Sternen. Sie leuchtet gelb, solange ein Effekt läuft.

- **Tippen** auf die Taste öffnet die Liste. Oben stehen „Kein Effekt“ und die fünf zuletzt benutzten, danach alle alphabetisch.
- **Drehen** blättert, zügiges Drehen springt schneller. Bleibst du kurz stehen, zeigt die Lampe den Effekt.
- **Tippen** übernimmt ihn. **Nach rechts oder unten wischen** verwirft ihn und stellt den vorherigen Effekt wieder her. War das Licht aus, geht es wieder aus.

Nach 30 Sekunden wird das Display dunkler, nach 5 Minuten geht es aus, außer beim laufenden Spektrum. Die erste Eingabe weckt es nur auf und schaltet nichts.

## 8. Musik mit Music Assistant

Nötig ist Music Assistant 2.11 oder neuer im selben Netzwerk. Der Ton kommt aus der 3,5-mm-Klinke mit Line-Pegel, also für Verstärker oder Aktivboxen, nicht für Kopfhörer. Bluetooth gibt es nicht.

1. Stell den Verstärker leise und schließe ihn an.
2. Öffne in Music Assistant die Einstellungen der Player. Dort erscheint „Knopf“ und möchte eingerichtet werden.
3. Starte die Einrichtung. Der Knopf zeigt einen sechsstelligen Code, den du in Music Assistant eingibst. Das ist nur einmal nötig.
4. Wähle „Knopf“ als Player und spiel etwas ab.

Die Lautstärke steht anfangs auf 30 %.

![Menüpunkt Musik, Läuft gerade, Spektrum und Lautstärke](docs/bilder/musik.png)

**Bedienen:** Öffne im App-Menü **Musik**, direkt vor den Einstellungen. Es gibt drei Seiten, zwischen denen du seitlich wischst: „Läuft gerade“ mit dem Cover, das Spektrum und die Mediathek.

| Geste | Wirkung in „Läuft gerade“ und Spektrum |
| --- | --- |
| Drehen | Lautstärke, sofort |
| Tippen | Pause und Weiter. Läuft nichts, öffnet sich die Mediathek |
| Tippen auf die Pfeile in „Läuft gerade“ | voriger oder nächster Titel, nach mehr als fünf Sekunden beginnt der Titel von vorn |
| Halten | Warteschlange. Tippen auf einen Titel springt dorthin, nach rechts wischen geht zurück |
| Seitlich wischen | nächste oder vorige Seite |
| Nach unten wischen | App-Menü, die Musik läuft weiter |

Solange Musik spielt und das Spektrum offen ist, bleibt das Display hell.

![Media-Player-Karte, Musikseite, Mediathek und Warteschlange](docs/bilder/mediathek.png)

**Mediathek:** Wähle Playlists, Alben, Radio oder „Zuletzt gehört“, drehe durch die Cover und tippe auf das mittlere, um es abzuspielen. Das ersetzt die laufende Warteschlange. Nach rechts wischen führt zurück. „Zuletzt gehört“ zeigt deine 30 zuletzt gespielten Alben, Playlists und Sender erscheinen dort nicht. Höchstens 1000 Einträge je Rubrik werden geladen.

Mediathek und Warteschlange laufen über Home Assistant. Dort muss die Integration „Music Assistant“ eingerichtet sein. Meldet die Mediathek „Knopf nicht gefunden“, lade die Integration in Home Assistant einmal neu.

**Andere Räume:** Lege im Dashboard eine Karte für einen Media-Player an, zum Beispiel „Mediensteuerung“. Auf dem Knopf zeigt sie Lautstärke und Titel, Tippen öffnet die Musikseite dieses Players. Nach rechts wischen führt zur Karte zurück. Mediathek und Warteschlange gibt es nur für Player aus Music Assistant, das Spektrum nur für den Knopf selbst. Zeigt die Karte den Knopf selbst, öffnet sich dieselbe Ansicht wie unter **Musik**.

## 9. Einstellungen am Knopf

![Einstellungen im App-Menü, die Liste, die Dashboard-Auswahl und eine Rückfrage](docs/bilder/einstellungen.png)

Wische nach unten ins App-Menü und drehe zu **Einstellungen**.

| Eintrag | Wirkung |
| --- | --- |
| Dashboard wählen | zeigt alle Dashboards, die der Benutzer des Knopfs sehen darf |
| Player ausschalten | der Knopf verschwindet als Player aus Music Assistant, Player in anderen Räumen lassen sich weiter bedienen |
| Ausgang: normal, +6 dB, +10 dB | hebt die Klinke an, wenn der Verstärker zu weit aufgedreht werden muss |
| Anzeige: 0°, 90°, 180°, 270° | dreht Bild und Touch im Uhrzeigersinn, zum Beispiel wenn die Kabel im Weg sind |
| Update über WLAN | öffnet die Update-Seite für zehn Minuten |
| WLAN einrichten | startet die Einrichtung aus Schritt 5 neu, die bisherigen Angaben bleiben als Vorgabe erhalten |

**Ausgang anheben:** Stell zuerst den Verstärker leise. Ein Begrenzer verhindert, dass laute Stellen übersteuern. Bei +10 dB klingt laute Musik etwas dichter. Dreh den Verstärker auch herunter, bevor du dort die Quelle wechselst.

## 10. Updates über WLAN

1. Öffne am Knopf **Einstellungen > Update über WLAN**. Er zeigt eine Adresse und einen Code.
2. Öffne die Adresse im Browser, wähle die Datei mit **update** im Namen aus dem Ordner [`firmware`](firmware) und gib den Code ein.
3. Warte, bis der Knopf neu startet. WLAN, Token, Dashboard und Kopplung bleiben erhalten.

Falsche oder beschädigte Dateien lehnt der Knopf ab. Stürzt eine neue Version gleich nach dem Start ab, kommt beim nächsten Start von selbst die alte zurück. Halten bricht ab, nach zehn Minuten schließt sich die Seite von allein.

**Per USB nur noch die Komplettdatei an 0x0.** Nach einem Update über WLAN kann die laufende Version an einer anderen Stelle im Speicher liegen. Eine Update-Datei an 0x20000 hätte dann keine Wirkung.

Erreichst du den Knopf im WLAN nicht, öffne **Einstellungen > WLAN einrichten**. Auf der Einrichtungsseite gibt es ebenfalls einen Link zum Aktualisieren.

## Wenn etwas nicht stimmt

| Problem | Lösung |
| --- | --- |
| Bild steht auf dem Kopf | **Einstellungen > Anzeige** antippen, bis es passt |
| Gerät startet ständig neu | siehe [Gerät startet ständig neu](#gerät-startet-ständig-neu) |
| „Token ungültig“ | Display gedrückt halten und in der Einrichtung einen neuen Token eintragen |
| „Suche dein WLAN“ | Der Knopf kann nur 2,4 GHz. Halten öffnet die Einrichtung |
| Dashboard fehlt in der Auswahl | Bei diesem Dashboard ist „Nur Administrator“ eingeschaltet, oder es ist nur für andere Benutzer sichtbar |
| „Keine passenden Karten“ | Das Dashboard enthält keine unterstützten Entitäten |
| Der Knopf fehlt in Music Assistant | Beide müssen im selben Netzwerk sein, und mDNS darf nicht blockiert werden. Prüfe auch, ob der Player eingeschaltet ist |
| Mediathek meldet „Knopf nicht gefunden“ | Integration „Music Assistant“ in Home Assistant neu laden |
| Cover fehlt | Der Knopf liest normale JPEG-Dateien und PNG bis 600 × 600 Pixel. Bei progressiven JPEG und größeren PNG zeigt er eine Schallplatte oder Note |
| Kein Ton | Der zweite Chip im Gerät schaltet den Ausgang frei. Das klappt mit seiner Originalfirmware, überschreibe ihn deshalb nicht |
| Drehrichtung vertauscht | `BOARD_REVERSE_RING` in `components/board/board.h` umstellen und selbst bauen |

Hilft das nicht, lege ein Issue an und füge die Ausgabe der seriellen Konsole bei. Prüfe vorher, dass keine privaten Angaben wie WLAN-Name, Adressen oder Gerätenamen darin stehen. Passwort und Token gibt die Firmware nicht aus.

## Sicherheit

WLAN-Passwort und Token liegen unverschlüsselt im Speicher des Geräts. Wenn du es weggibst oder verlierst, lösche den Token in Home Assistant. Der Knopf kann nur bedienen, was in seinem Dashboard steht. Mit seinem Token ließe sich aber alles steuern, was der Benutzer „Knopf“ darf. Die Update-Seite ist nur offen, solange du sie am Knopf öffnest. Nutze sie nur im eigenen WLAN, denn die Übertragung ist nicht verschlüsselt.

**Vor dem Weitergeben** löschst du auch die Daten im Gerät:

    python -m esptool --chip esp32s3 --port COM5 erase-flash
