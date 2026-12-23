# HU-061: reloj del clima con ESP8266

Firmware alternativo en español (Guatemala) para el kit HU-061: módulo ESP-01/ESP-01S (1 MB) y pantalla OLED I2C de 0,96".

Usa [Open-Meteo](https://open-meteo.com) para el clima y NTP para la hora. No necesita cuentas ni claves de API.

## Funciones

- Fecha, hora, clima actual y pronóstico de 3 días.
- Portal de configuración (red `RelojClima`, `http://192.168.4.1`).
- Página web en `http://relojclima.local` y actualización por Wi-Fi (OTA). Usuario `admin`; la clave se elige en el portal.
- Ahorro de energía: la pantalla se apaga al minuto y el Wi-Fi solo se enciende para consultar el clima, cada 30 minutos.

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

Además, une `IO0` con `GND` antes de alimentar el módulo.

Conviene guardar antes una copia del firmware original (cambia `COM7` por tu puerto):

```powershell
python -m pip install esptool platformio
python -m esptool --port COM7 read-flash 0 ALL original.bin
```

Después desconecta y vuelve a conectar el adaptador, y graba:

```powershell
python -m platformio run -d firmware -e esp01_1m -t upload --upload-port COM7
```

## Actualización por Wi-Fi

Mantén el botón para encender el Wi-Fi y ejecuta:

```powershell
$env:RELOJ_CLAVE = "tu_clave_de_administracion"
python -m platformio run -d firmware -e ota -t upload
```

La página y el OTA usan HTTP sin cifrar: úsalos solo en tu red local.

## Manual del kit

Hojas del manual original del fabricante: componentes, esquema eléctrico y montaje. Pertenecen a sus autores y no están cubiertas por la licencia MIT de este repositorio.

![Manual HU-061: componentes y esquema](docs/manual-hoja1.webp)

![Manual HU-061: pasos de montaje](docs/manual-hoja2.webp)

## Licencia

[MIT](LICENSE)
