<div align="center">

<p align="center">
  <img src="logo.png" alt="Guiak" width="360" />
</p>

# Guiak
### *Assistive Indoor Beacon & Hybrid GPS-BLE Navigation Ecosystem for Educational Institutions*
**[guiak.com](https://guiak.com)**

<p align="center">
  <a href="https://guiak.com"><img src="https://img.shields.io/badge/Website-guiak.com-00C49F?style=for-the-badge" alt="Website" /></a>
  &nbsp;&nbsp;
  <a href="./apk/guiak-app-v3.5.apk"><img src="https://img.shields.io/badge/Android_App_v3.5-Download_APK-3DDC84?style=for-the-badge&logo=android&logoColor=white" alt="Download Android APK v3.5" /></a>
  &nbsp;&nbsp;
  <a href="./setup/index.html"><img src="https://img.shields.io/badge/Web_Serial-1--Click_Flasher-FFD700?style=for-the-badge&logo=arduino&logoColor=black" alt="Web Serial 1-Click Flasher" /></a>
</p>

---

### Select Language / Selecciona Idioma / Tria Llengua

<p align="center">
  <a href="#english-documentation"><img src="https://img.shields.io/badge/Language-English-007ACC?style=flat-square" alt="English" /></a>
  &nbsp;&nbsp;
  <a href="#documentacion-en-castellano"><img src="https://img.shields.io/badge/Idioma-Castellano-EA4335?style=flat-square" alt="Castellano" /></a>
  &nbsp;&nbsp;
  <a href="#documentacio-en-catala"><img src="https://img.shields.io/badge/Llengua-Catala-FBBC05?style=flat-square" alt="Catala" /></a>
</p>

*(Click any language button above or expand the interactive sections below)*

</div>

> [!IMPORTANT]
> ### Project Continuity Notice / Aviso de Continuidad / Avis de Continuitat
> **English:** **Guiak** is the direct evolution and official successor of the legacy **SONA** project. The original SONA codebase was initially conceived as an educational prototype for the **mSchools** competition. Following that phase, the author evolved the architecture into an independent, personal initiative to support visually impaired navigation not only in schools and institutes, but also across public buildings and facilities. Consequently, the legacy SONA competition repository is permanently discontinued and will receive no further updates or bug fixes. All active development is maintained exclusively at [guiak.com](https://guiak.com).
>
> **Castellano:** **Guiak** es la evolucion directa y sucesor oficial del proyecto heredado **SONA**. El repositorio original de SONA nacio como prototipo educativo para presentarse al concurso **mSchools**. Tras esa etapa inicial, su autor ha evolucionado el sistema hacia un proyecto personal e independiente con una meta mas amplia: ayudar a personas con discapacidad visual a orientarse tanto en institutos y centros educativos como en edificios publicos. Por ello, el repositorio inicial de SONA queda permanentemente descontinuado y el desarrollo activo continua exclusivamente dentro del ecosistema Guiak en [guiak.com](https://guiak.com).
>
> **Catala:** **Guiak** es l'evolucio directa i successor oficial del projecte heretat **SONA**. El repositori original de SONA va neixer com a prototip educatiu per a presentar-se al concurs **mSchools**. Despres d'aquella etapa inicial, el seu autor ha evolucionat el sistema cap a un projecte personal i independent amb una meta mes amplia: ajudar persones amb discapacitat visual a orientar-se tant a instituts i centres educatius com a edificis publics. Per aixo, el repositori inicial de SONA queda permanentment descontinuat i el desenvolupament actiu continua exclusivament dins l'ecosistema Guiak a [guiak.com](https://guiak.com).

> [!WARNING]
> ### Estado de Desarrollo y Accesibilidad / Development & Accessibility Status / Estat de Desenvolupament i Accessibilitat
> **Castellano:** Este proyecto se encuentra en **desarrollo activo continuo y NO está perfeccionado al 100%**. Cada vez se sigue desarrollando y mejorando más. Aunque la versión **v3.5** ya incorpora intro y menú 100% auditivos manejables con botones de volumen, navegación híbrida GPS → BLE y configuración Zero-Config, **seguimos perfeccionando la accesibilidad real con personas ciegas de forma continua**.
>
> **English:** This project is under **active continuous development and is NOT 100% perfected**. While **v3.5** introduces a 100% auditory onboarding & volume-button menu, hybrid GPS → BLE guidance, and Zero-Config auto-discovery, **real-world accessibility refinement for blind users remains an ongoing priority**.
>
> **Catala:** Aquest projecte es troba en **desenvolupament actiu continu i NO està perfeccionat al 100%**. Tot i que la versió **v3.5** ja incorpora intro i menú 100% auditius amb botons de volum, navegació híbrida GPS → BLE i auto-descobriment Zero-Config, **continuem millorant l'accessibilitat real per a persones cegues de forma prioritària**.

---

<details open>
<summary><h2 id="english-documentation" style="display:inline-block; cursor:pointer;">English Documentation (Click to Collapse / Expand)</h2></summary>
<br>

### 1. System Overview
**Guiak** is an embedded IoT accessibility ecosystem engineered for classroom door frames and public buildings. Combining **Bluetooth Low Energy (BLE GATT + continuous 10 Hz advertising)**, **Hybrid GPS → BLE navigation**, and **acoustic wayfinding**, it enables blind and visually impaired students to approach buildings from afar via GPS/compass and automatically switch to centimeter-level door radio precision once in BLE range.

By centralizing device management, door coordinates, schedules, and telemetry in **Firebase Realtime Database**, multiple Arduino / ESP32-S3 nodes can safely share a single Firebase database without collisions or manual code editing.

---

### 2. Key Capabilities (v3.5)
- **Dual-Platform Hardware Abstraction:** Unified codebase for **ESP32-S3** (battery powered + I2S digital audio) and **Arduino UNO R4 WiFi** (12-bit DAC / buzzer + ESP32-S3 Wi-Fi/BLE bridge).
- **1-Click Web Serial Flasher & Configurator (`setup/index.html`):** Flash the precompiled firmware (`setup/firmware/guiak_unor4wifi.bin`) directly from Chrome/Edge via USB Web Serial (native BOSSA / SAM-BA protocol — no Arduino IDE required) and provision Wi-Fi, Firebase URL, classroom info, and GPS coordinates straight to EEPROM/NVS.
- **Multi-Arduino Safe Shared Firebase:** Every board derives a unique MAC `deviceId`, performs additive auto-bootstrap (`PATCH`), isolates conflicting `roomCode`s automatically (`<roomCode>_<MAC4>`), reads global emergencies from `/school/mode`, and writes student presence to per-node paths (`/students/{id}/sightings/{nodeKey}`).
- **Zero-Config BLE Cloud Auto-Discovery (`0xFD05`):** Door nodes expose their Firebase URL and GPS coordinates over BLE characteristic `0000FD05`. Blind users never configure URLs or tokens on their phone—simply passing near any door teaches the app the entire school's Firebase map automatically (cached offline).
- **Hybrid GPS → BLE Precision Handoff:** Guides the user from hundreds of meters away using GPS + compass (*straight / left / right / behind*), then automatically switches to continuous BLE radio proximity once in antenna range.
- **Smart Operational Schedule (06:30 – 20:30):** Optional Wi-Fi schedule that saves **10 hours 30 minutes** of Wi-Fi radio power every day by turning Wi-Fi off overnight (`20:30 – 06:30`).
- **Offline Resilience Event Buffer & POST Failover Alarm:** Circular offline queue plus POST self-test with 5-second failover alarm (**Buzzer → Speaker → Status LED**).

---

### 3. Quick Start: Web Serial Flasher & Localhost Setup Panel
You do **not** need Arduino IDE to flash or configure an Arduino UNO R4 WiFi node:

1. Start a local web server in the `setup/` folder (Web Serial requires `https://` or `http://localhost`):
   ```bash
   python3 -m http.server 8787 --bind 127.0.0.1 --directory setup
   ```
2. Open **[http://localhost:8787](http://localhost:8787)** in **Google Chrome, Edge, or Brave**.
3. Click **"Instalar Firmware Guiak (UNO R4 WiFi)"** to flash [`setup/firmware/guiak_unor4wifi.bin`](./setup/firmware/guiak_unor4wifi.bin) directly via Web Serial in ~10 seconds.
4. Paste your **Firebase Realtime Database URL**, click **"Copiar database.rules.json"** (from [`setup/database.rules.json`](./setup/database.rules.json)) and publish those rules in Firebase Console.
5. Enter your **Wi-Fi SSID/password**, **unique room code**, capture **GPS coordinates** of the door, and click **"Guardar en placa + inicializar Firebase"**.

*(For local compilation from source in Arduino IDE, copy [`secrets.h.example`](./secrets.h.example) to `secrets.h`—which is git-ignored—or leave defaults and configure via Web Serial).*

---

### 4. Pin Connection Mapping

#### ESP32-S3 DevKit-C
| Peripheral | Function | GPIO Pin | Notes |
| :--- | :--- | :---: | :--- |
| **I2S DAC / Amp** | BCLK / LRC / DIN / SD_MODE | **15 / 16 / 17 / 18** | MAX98357A / PCM5102 |
| **MFRC522 RFID** | SS / SCK / MOSI / MISO / RST | **10 / 12 / 11 / 13 / 9** | Optional SPI reader |
| **Sensors & I/O** | Battery ADC / Button / LED / Buzzer | **4 / 0 / 48 / 47** | Pull-up active LOW button |

#### Arduino UNO R4 WiFi
| Peripheral | Function | Board Pin | Notes |
| :--- | :--- | :---: | :--- |
| **Audio Output** | Analog DAC / Tone Buzzer | **A0 / D5** | 12-bit DAC + PWM fallback |
| **MFRC522 RFID** | SS / SCK / MOSI / MISO / RST | **D10 / D13 / D11 / D12 / D9** | Optional SPI reader |
| **Controls** | Test / Config Button | **D7** | Internal pull-up |

---

### 5. Multi-Node Firebase Cloud Architecture

```json
/
├── school/
│     ├── info                <-- Ecosystem metadata & building name
│     └── mode                <-- Global read-only { lockdown, evacuation } for all nodes
├── nodes/{nodeKey}/
│     ├── config              <-- deviceId (MAC), roomName, floor, lat, lng, volume, thresholds
│     ├── status              <-- Heartbeat, online, battery %, Wi-Fi RSSI, coords, uptime
│     ├── command             <-- Per-door remote command ("idle", "trigger_sound", "reboot"...)
│     ├── presence/{student}  <-- Students currently inside/near this doorway
│     └── logs/               <-- Chronological audit trail
├── students/{studentId}/
│     ├── lastSeen            <-- Latest detected room across the institution
│     └── sightings/{nodeKey} <-- Collision-free per-door detections when multiple nodes see the same student
└── alerts/{nodeKey}          <-- Urgent SOS assistance alerts
```

---

### 6. Guiak Mobile App for Android v3.5 (Download APK)
- **Direct Download:** [`apk/guiak-app-v3.5.apk`](./apk/guiak-app-v3.5.apk) (Android 7.0+ / API 24+).
- **Trilingual (Castellano, English, Català):** Pre-recorded studio voices generated with ElevenLabs + localized TTS and UI.

#### Key Mobile Features (v3.5):
1. **100% Auditory Language Onboarding (Volume Buttons Only):** Speaks instructions automatically on launch—**Volume Up** for Castellano, **Volume Down** for English, **Volume Up + Down together** for Català—followed by auditory confirmation (**Up = Yes**, **Down = No**).
2. **100% Auditory Main Menu (Volume Buttons Only):** **Volume Down (−)** cycles through all 6 actions reading each aloud, **Volume Up (+)** executes the focused option, and **Both together** repeats help. The tutorial plays only once and announces immediately whether a door is nearby.
3. **Zero-Config Cloud Discovery:** Automatically reads `0xFD05` from any Guiak door over BLE to learn the school's Firebase URL and cache all door GPS coordinates offline.
4. **Hybrid GPS → BLE Precision Mode:** Guides from afar with GPS + compass, then auto-switches to continuous 10 Hz BLE precision with rapid Kalman/EMA distance filtering and acoustic sonar pings.
5. **Instant Door Ringing & Arrival Confirmation:** Triggers the physical door buzzer/speaker via BLE GATT (`0xFD01`) with clean auto-disconnect so BLE advertising never stalls.

</details>

---

<details>
<summary><h2 id="documentacion-en-castellano" style="display:inline-block; cursor:pointer;">Documentacion en Castellano (Haz clic para Desplegar / Contraer)</h2></summary>
<br>

### 1. Descripcion General
**Guiak** es un sistema embebido de accesibilidad disenado para los marcos de las puertas de aulas y edificios publicos. Combina **Bluetooth Low Energy (BLE continuo 10 Hz + GATT)**, **navegacion hibrida GPS → BLE** y **ecolocalizacion acustica**, permitiendo a personas con discapacidad visual aproximarse a distancia mediante GPS/brujula y cambiar automaticamente a precision por radio BLE al acercarse a la puerta.

Gracias a **Firebase Realtime Database** y al configurador **Web Serial**, varios Arduinos / ESP32-S3 comparten el mismo Firebase sin pisarse ni requerir Arduino IDE para desplegarse.

---

### 2. Novedades y Capacidades Principales (v3.5)
- **Flasheador Web Serial en 1 Clic (`setup/index.html`):** Permite instalar el firmware oficial ([`setup/firmware/guiak_unor4wifi.bin`](./setup/firmware/guiak_unor4wifi.bin)) directamente desde Chrome/Edge por USB (protocolo BOSSA / SAM-BA nativo, sin instalar Arduino IDE ni `.exe`) y guardar Wi-Fi, Firebase, aula y coordenadas GPS en EEPROM/NVS.
- **Multi-Arduino en un mismo Firebase sin colisiones:** Cada placa usa su `deviceId` hardware por MAC, se auto-registra con `PATCH` aditivo sin borrar otras placas, activa aislamiento automatico (`<roomCode>_<MAC4>`) si dos placas repiten codigo de aula, lee emergencias globales en `/school/mode` y escribe detecciones en `/students/{id}/sightings/{nodeKey}`.
- **Auto-descubrimiento Zero-Config por BLE (`0xFD05`):** El alumno ciego **nunca** tiene que escribir URLs de Firebase ni configurar nada en su movil. Al pasar cerca de cualquier puerta Guiak, la app lee `0xFD05` en segundo plano, aprende el Firebase del centro y descarga/cachea todas las puertas con GPS.
- **Navegacion Hibrida GPS → Radio BLE:** Guia a larga distancia por GPS y brujula (*recto / derecha / izquierda / detras*) y cambia automaticamente a modo radio de precision al entrar en el alcance de la antena BLE.
- **Horario Escolar Inteligente (06:30 – 20:30):** Opcional desde el panel web; ahorra **10 horas y 30 minutos** de encendido Wi-Fi al dia apagando la radio Wi-Fi durante la noche (`20:30 – 06:30`).
- **Soporte Dual (ESP32-S3 y Arduino UNO R4 WiFi), Buffer Offline y Alarma Failover POST de 5s.**

---

### 3. Puesta en Marcha Rapida (Panel Web Serial en `localhost`)
No necesitas abrir Arduino IDE para flashear ni configurar placas:

1. Levanta un servidor local en la carpeta `setup/` (Web Serial exige `https://` o `http://localhost`):
   ```bash
   python3 -m http.server 8787 --bind 127.0.0.1 --directory setup
   ```
2. Abre **[http://localhost:8787](http://localhost:8787)** en **Google Chrome, Edge o Brave**.
3. Pulsa **"Instalar Firmware Guiak (UNO R4 WiFi)"** para flashear el `.bin` oficial por USB en ~10 segundos.
4. Pega la URL de tu **Firebase Realtime Database**, pulsa **"Copiar database.rules.json"** ([`setup/database.rules.json`](./setup/database.rules.json)) y publicalas en Firebase Console → Reglas.
5. Introduce tu **Wi-Fi**, un **codigo unico de aula**, pulsa **"Capturar coordenadas GPS actuales"** y dale a **"Guardar en placa + inicializar Firebase"**.

*(Si prefieres compilar localmente desde codigo fuente, copia [`secrets.h.example`](./secrets.h.example) a `secrets.h`, ignorado por Git).*

---

### 4. Aplicacion Movil Guiak para Android v3.5 (Descarga de APK)
- **Descarga directa:** [`apk/guiak-app-v3.5.apk`](./apk/guiak-app-v3.5.apk) (Android 7.0 o superior).
- **Trilingue (Castellano, English, Catala):** Voces de estudio generadas con ElevenLabs + TTS y textos completos en los 3 idiomas.

#### Funcionalidades Principales de la App v3.5:
1. **Intro de Idioma 100% Auditiva (solo botones de volumen):** Al abrir la app habla automaticamente: **Volumen Arriba** = Castellano, **Volumen Abajo** = English, **Arriba + Abajo a la vez** = Catala, con confirmacion auditiva (**Arriba = Si**, **Abajo = No**).
2. **Menu Principal 100% Auditivo (solo botones de volumen):** **Volumen Abajo (−)** avanza por las 6 opciones leyendolas con voz ElevenLabs, **Volumen Arriba (+)** ejecuta la opcion activa y **Ambos a la vez** repite la ayuda. El tutorial solo suena la primera vez; en aperturas posteriores indica directamente si estas cerca de una puerta o no.
3. **Zero-Config + Navegacion Hibrida GPS → BLE:** Aprende automaticamente el Firebase y las coordenadas desde el Arduino por BLE (`0xFD05`), guia por GPS a distancia y pasa a precision BLE en decimas de metro al entrar en rango.
4. **Hacer Sonar Puerta, Confirmar Llegada y Radar Sonoro:** Disparo acustico GATT instantaneo con desconexion limpia y pitidos progresivos de proximidad.

</details>

---

<details>
<summary><h2 id="documentacio-en-catala" style="display:inline-block; cursor:pointer;">Documentacio en Catala (Fes clic per Desplegar / Contraure)</h2></summary>
<br>

### 1. Descripcio General
**Guiak** es un ecosistema d'accessibilitat IoT dissenyat per als marcs de les portes d'aules i edificis publics. Combina **Bluetooth Low Energy (BLE continu 10 Hz + GATT)**, **navegacio hibrida GPS → BLE** i **ecolocalitzacio acustica**, permetent a l'alumnat amb discapacitat visual apropar-se a distancia amb GPS/bruixola i canviar automaticament a precisio de radio BLE en apropar-se a la porta.

---

### 2. Novetats i Capacitats Principals (v3.5)
- **Flashejador Web Serial en 1 Clic (`setup/index.html`):** Instal·la el firmware oficial ([`setup/firmware/guiak_unor4wifi.bin`](./setup/firmware/guiak_unor4wifi.bin)) directament des de Chrome/Edge per USB (protocol BOSSA / SAM-BA natiu, sense Arduino IDE) i desa Wi-Fi, Firebase, aula i coordenades GPS a l'EEPROM/NVS.
- **Multi-Arduino compartint Firebase sense col·lisions:** ID de maquinari unic per MAC (`deviceId`), auto-bootstrap additiu (`PATCH`), aillament automatic en cas de codi duplicat, modes globals a `/school/mode` i deteccions per aula a `/students/{id}/sightings/{nodeKey}`.
- **Auto-descobriment Zero-Config per BLE (`0xFD05`):** L'usuari cec no ha de configurar res al mobil; en passar a prop de qualsevol porta Guiak, l'app apren el Firebase del centre i descarrega totes les portes amb GPS (amb memoria cau offline).
- **Horari Escolar Intel·ligent (06:30 – 20:30):** Estalvia **10 hores i 30 minuts** d'encesa Wi-Fi al dia apagant-lo durant la nit.

---

### 3. Posada en Marxa Rapida (Panel Web Serial a `localhost`)
1. Inicia un servidor local a la carpeta `setup/`:
   ```bash
   python3 -m http.server 8787 --bind 127.0.0.1 --directory setup
   ```
2. Obre **[http://localhost:8787](http://localhost:8787)** a **Chrome, Edge o Brave**.
3. Prem **"Instalar Firmware Guiak (UNO R4 WiFi)"**, copia les regles de [`setup/database.rules.json`](./setup/database.rules.json) a Firebase Console, introdueix Wi-Fi, aula i coordenades GPS, i prem **"Guardar en placa + inicializar Firebase"**.

---

### 4. Aplicacio Mobil Guiak per a Android v3.5 (Descarrega d'APK)
- **Descarrega directa:** [`apk/guiak-app-v3.5.apk`](./apk/guiak-app-v3.5.apk) (Android 7.0 o superior).
- **Trilingue (Castella, Angles, Catala):** Introduccio i menu principal 100% auditius amb veus d'ElevenLabs controlats nomes amb els botons fisics de volum (**Volum Amunt + Avall alhora** per triar Catala), Zero-Config per BLE (`0xFD05`) i navegacio hibrida **GPS → Radio BLE**.

</details>

---

### License / Licencia / Llicencia
Copyright (c) 2026 **EloyGM** ([guiak.com](https://guiak.com) / [@eloygumo](https://github.com/eloygumo)). All rights reserved / Todos los derechos reservados / Tots els drets reservats.  
Consult [`LICENSE`](./LICENSE) for full legal terms and conditions.
