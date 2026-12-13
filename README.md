# VST3 Live Host

Host de plugins VST3 de codigo abierto para sonido en directo en Windows.
Pensado para convivir con Reaper (u otro programa de multipista) y procesar
las cadenas de plugins, localmente o, en futuras versiones, en un PC servidor
conectado por Dante o MADI.

> **Estado: version 0.1 (esqueleto).** Primera base funcional. Todavia no hay
> escenas, sesiones guardadas ni control remoto: ver la hoja de ruta.

## Que hace la version 0.1

- Escanea y recuerda los plugins VST3 instalados.
- Una cadena de plugins en serie para un canal estereo (entradas 1-2 -> salidas 1-2).
- Abrir la interfaz de cada plugin, bypass, subir, bajar y quitar.
- Medidores de entrada y salida.
- Eleccion de dispositivo de audio, frecuencia y tamano de buffer
  (los ajustes se recuerdan al reabrir).

Limitaciones conocidas de esta version: solo un canal estereo, la cadena no se
guarda al cerrar y los plugins que no admiten estereo pueden no funcionar.

## Como obtener el .exe (sin instalar nada en tu PC)

1. Crea una cuenta gratuita en https://github.com
2. Crea un repositorio nuevo (boton **New**). Al crearlo, en "Add a license"
   elige **GNU Affero General Public License v3.0**.
3. Sube el contenido de esta carpeta al repositorio. En la pagina del
   repositorio: **Add file > Upload files** y arrastra todo el contenido.
   La carpeta oculta `.github` es imprescindible: si no se sube con el
   arrastre, crea el archivo a mano con **Add file > Create new file**, escribe
   como nombre `.github/workflows/build.yml` y pega el contenido del archivo
   del mismo nombre.
4. Ve a la pestana **Actions**. Si GitHub pide activarlas, acepta. La
   compilacion arranca sola con cada cambio (tarda unos 10-15 minutos la
   primera vez).
5. Cuando termine con un check verde, entra en esa ejecucion y, abajo, en
   **Artifacts**, descarga `VST3LiveHost-windows-x64`. Dentro esta el
   `VST3LiveHost.exe`.

Si la ejecucion falla (aspa roja), abre el paso que fallo, copia el texto del
error y pasaselo a quien te ayuda con el codigo.

### Versiones publicadas (opcional)

Si creas una "etiqueta" que empiece por `v` (por ejemplo `v0.1.0`), el .exe se
publica ademas en la seccion **Releases** del repositorio, con un enlace de
descarga permanente.

## Primer uso

1. Abre `VST3LiveHost.exe`. Windows puede avisar de "editor desconocido": el
   programa no esta firmado. Elige **Mas informacion > Ejecutar de todas formas**.
2. **Dispositivo de audio...**: elige tu interfaz, la frecuencia y el buffer.
3. **Gestionar plugins...**: pulsa *Scan* y escanea la carpeta de VST3
   (`C:\Program Files\Common Files\VST3`).
4. **+ Anadir plugin**: elige un plugin de la lista (agrupados por fabricante).
5. Doble clic en un plugin de la cadena para abrir su interfaz.

## ASIO (Dante Virtual Soundcard, interfaces MADI...)

Sin ASIO el programa usa los controladores normales de Windows, suficientes
para probar. Para usar controladores ASIO:

1. Descarga el SDK de ASIO en https://www.steinberg.net/asiosdk
   (licencia doble; para este proyecto abierto se usa la opcion GPLv3).
2. Descomprimelo y sube su contenido a `third_party/asiosdk/` en tu
   repositorio (debe existir `third_party/asiosdk/common/iasiodrv.h`).
3. GitHub vuelve a compilar y el nuevo .exe incluye ASIO.

## Hoja de ruta

- [ ] Fase 1: escenas/snapshots, guardar y cargar sesiones, varios canales.
- [ ] Fase 2: control por MIDI y OSC (cambio de escena desde la mesa).
- [ ] Fase 3: motor sin ventana en un PC servidor + control remoto por red.

## Licencia

El programa usa JUCE (AGPLv3), por lo que se distribuye bajo
**GNU Affero General Public License v3.0**.
