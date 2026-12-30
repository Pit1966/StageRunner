# StageRunner als AppImage

Im Git-Hauptverzeichnis ausführen:

```bash
./StageRunner/platforms/linux/build-appimage.sh
```

Das Skript nimmt den vorhandenen Build unter `build-Desktop-Release` und legt
das x86-64-AppImage in `build-Desktop-Release/appimage` ab. Optional lassen sich
Build- und Ausgabeverzeichnis als erstes und zweites Argument angeben.

Zum Packen werden Bash, die Linux-ELF-Werkzeuge `ldd` und `strip`, `rg`,
`ffprobe` sowie die zum Build passende Qt-6-Installation mit X11, Wayland,
Multimedia und SQLite benötigt. Das Skript verwendet `qmake6` zur Ermittlung
der Qt-Pfade. `QMAKE` kann auf das passende qmake zeigen. Zum Erzeugen des
AppImages verwendet es `APPIMAGETOOL`, `appimagetool` aus dem Suchpfad oder das
mit `linuxdeployqt` mitgelieferte `appimagetool`. Letzteres wird lokal extrahiert
und benötigt zum Packen kein FUSE.

Das Paket enthält die gebauten StageRunner-I/O-Plugins und Qt mit
FFmpeg-Multimedia und SDL2. Für den Dauerhinweis von Audioclips verwendet
StageRunner im AppImage ein kleines Hilfsprogramm auf Basis von FFprobe.
Das Zielsystem stellt glibc und die Grafikschnittstellen. USB-/HID-Geräte
brauchen auf dem Zielrechner die passenden Geräteberechtigungen.

Die Datei kann direkt ausgeführt werden. Auf einem Rechner ohne FUSE lässt
sie sich mit `--appimage-extract` entpacken und über `squashfs-root/AppRun`
starten. Beim Kopieren gegebenenfalls das Ausführungsrecht mit `chmod +x`
wieder setzen.

Das Skript übernimmt die FFmpeg-Bibliotheken vom Build-System. Für ein
Paket zur Weitergabe müssen diese und `ffprobe` aus einem Build ohne
`--enable-nonfree` stammen. [FFmpeg-Lizenzhinweise](https://ffmpeg.org/legal.html)

## AppImage für glibc 2.31

Auf einem x86-64-Linux-Rechner mit Bubblewrap, Python 3, `tar` und dem lokalen
`appimagetool` oder `linuxdeployqt` im Suchpfad:

```bash
./StageRunner/platforms/linux/bullseye-container.sh \
    /src/StageRunner/platforms/linux/bullseye-build.sh all
```

Der Container verwendet das offizielle Debian-11-Image und läuft auf Leap
ohne Systeminstallation. Der StageRunner-Quellbaum wird schreibgeschützt
eingebunden. Das Container-Dateisystem liegt in `build-bullseye/rootfs`.
Quellarchive und Kompilate bleiben unter `build-bullseye/data` und können
beim nächsten Build wiederverwendet werden. `BUILD_JOBS` begrenzt die
parallelen Compilerprozesse.

Der Quellbuild verwendet Qt 6.11.3 und FFmpeg 7.1.5. Qt nutzt in dieser
Variante PulseAudio, auf einem PipeWire-Desktop über dessen PulseAudio-Dienst.
Die FFmpeg-Konfiguration nutzt Software-Dekoder und enthält keine
`--enable-nonfree`-Komponenten. Das AppImage erscheint unter
`build-bullseye/data/appimage`. Die Paketierung prüft die glibc-Symbolversionen
der ELF-Dateien einschließlich des AppImage-Starters.

Für einen Neubau nach Änderungen an StageRunner genügt der Schritt
`appimage` anstelle von `all`, sobald `setup` und `dependencies`
vollständig gelaufen sind. Ohne Argumente öffnet `bullseye-container.sh`
eine Shell im Container. `getconf GNU_LIBC_VERSION` zeigt dort die verwendete
glibc-Version.
