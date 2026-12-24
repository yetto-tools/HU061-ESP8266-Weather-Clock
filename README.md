# HU-061: reloj del clima con ESP8266

Firmware alternativo en español (Guatemala) para el kit HU-061: módulo ESP-01/ESP-01S (1 MB) y pantalla OLED I2C de 0,96".

Usa [Open-Meteo](https://open-meteo.com) para el clima y NTP para la hora. No necesita cuentas ni claves de API.

## Funciones

- Fecha, hora, clima actual y pronóstico de 3 días.
- Portal de configuración (red `RelojClima`, `http://192.168.4.1`).
- Página web en `http://relojclima.local` y actualización por Wi-Fi (OTA). Usuario `admin`; la clave se elige en el portal.
- Con la pantalla apagada, el LED del ESP-01S destella cada 3 segundos para indicar que sigue encendido.
- Barra animada mientras se conecta o consulta el clima, y barra con porcentaje durante la actualización OTA.
- Ahorro de energía: la pantalla se apaga al minuto y el Wi-Fi solo se enciende para consultar el clima, cada 30 minutos.

## Pantallas

![Vista previa simulada de las pantallas](docs/pantallas.png)

1. **Reloj:** fecha, día, hora y temperatura.
2. **Ahora y mañana:** icono, temperatura, sensación, humedad, estado y viento, más el pronóstico de mañana.
3. **Pronóstico de 3 días:** icono, mínima y máxima.

La barra inferior indica la vista actual y la ciudad. Las vistas avanzan solas cada 5 segundos y el botón permite adelantarlas.

La imagen es una simulación hecha en el PC con datos de ejemplo. Para generarla de nuevo, después de compilar una vez:

```powershell
python tools/vista_previa.py
```

## Primera configuración

1. Enciende el reloj. La primera vez muestra **Modo configuración**.
2. Conéctate a la red `RelojClima` y abre `http://192.168.4.1`.
3. Elige tu red Wi-Fi (de 2,4 GHz) y escribe su clave.
4. Define una **clave de administración** de al menos 8 caracteres.
5. Revisa ciudad y país (por defecto `Ciudad de Guatemala`, `GT`) y guarda.

El portal se cierra y el reloj se reinicia si pasan 5 minutos sin terminar. La zona horaria se ajusta sola según la ciudad.

Desde la página web puedes cambiar la ciudad o borrar el Wi-Fi y los ajustes.

## Botón

| Acción | Resultado |
|---|---|
| Pulsación corta | Enciende la pantalla o cambia de vista |
| Mantener 1,5 s | Wi-Fi y página web durante 5 minutos; muestra la IP |
| Mantenerlo al encender, mientras la pantalla lo pide | Abre el portal de configuración |

## Pines

| Pin del ESP-01 | Uso |
|---|---|
| IO0 | SDA de la OLED |
| IO2 | SCL de la OLED |
| RX (GPIO3) | Botón a GND |

## Primera grabación por cable

Con un adaptador USB-serie **de 3,3 V** (nunca 5 V):

![Conexión del adaptador USB-serie al ESP-01](docs/conexion-programacion.svg)

| Adaptador | ESP-01 |
|---|---|
| 3V3 | 3V3 y EN |
| GND | GND |
| TXD | RX |
| RXD | TX |

Además, une `IO0` con `GND` antes de alimentar el módulo. Ese puente es solo para grabar: quítalo al terminar, o el reloj no arrancará.

Conviene guardar antes una copia del firmware original (cambia `COM7` por tu puerto):

```powershell
python -m pip install esptool platformio
python -m esptool --port COM7 read-flash 0 ALL original.bin
```

Después desconecta y vuelve a conectar el adaptador, y graba:

```powershell
python -m platformio run -d firmware -e esp01_1m -t upload --upload-port COM7
```

Para volver al firmware original, con el módulo otra vez en modo de programación:

```powershell
python -m esptool --port COM7 write-flash 0 original.bin
```

La copia puede contener la clave de tu Wi-Fi: no la compartas.

## Actualización por Wi-Fi

Mantén el botón para encender el Wi-Fi y ejecuta:

```powershell
$env:RELOJ_CLAVE = "tu_clave_de_administracion"
python -m platformio run -d firmware -e ota -t upload
```

La página y el OTA usan HTTP sin cifrar: úsalos solo en tu red local.

## Estructura

| Ruta | Contenido |
|---|---|
| `firmware/src/main.cpp` | Todo el programa |
| `firmware/platformio.ini` | Entornos `esp01_1m` (cable) y `ota` (Wi-Fi) |
| `firmware/src/meteocons.h` | Iconos del clima |
| `tools/vista_previa.py` | Simulador de las pantallas |
| `docs/` | Diagrama de conexión, vista previa y hojas del manual |

## Estado

El firmware actual está en el reloj; el destello del LED y la actualización por OTA funcionan. Falta confirmar el ahorro de energía y la página web.

## Manual del kit

Hojas del manual original del fabricante: componentes, esquema eléctrico y montaje. Pertenecen a sus autores y no están cubiertas por la licencia MIT de este repositorio.

![Manual HU-061: componentes y esquema](docs/manual-hoja1.webp)

![Manual HU-061: pasos de montaje](docs/manual-hoja2.webp)

## Créditos

- El diseño de las pantallas se basa en [kyuucr/hu061-openmeteo-fw](https://github.com/kyuucr/hu061-openmeteo-fw) (MIT, Copyright (c) 2026 CR).
- Los iconos Meteocons vienen de [ThingPulse esp8266-weather-station](https://github.com/ThingPulse/esp8266-weather-station) (MIT, Copyright (c) 2015 Daniel Eichhorn). Su licencia está en `firmware/src/meteocons.h`.
- Los datos del clima son de [Open-Meteo](https://open-meteo.com).

## Licencia

[MIT](LICENSE)
