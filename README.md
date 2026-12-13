# AVBLiveRack

Rack de plugins VST3 de codigo abierto para sonido en directo en Windows.
Pensado para convivir con Reaper (u otro programa de multipista) y procesar
las cadenas de plugins de hasta 128 canales, localmente o, en futuras
versiones, en un PC servidor conectado por Dante o MADI.

> **Estado: version 0.2.** Interfaz inspirada en los racks de directo
> (canales en capas de 16, plugins en cajas azules, biblioteca a la derecha).
> Todavia no hay escenas ni control remoto: ver la hoja de ruta.

## Que hace la version 0.2

- **Hasta 128 canales**, cada uno mono o estereo, con su propia cadena de
  hasta 10 plugins en serie, fader, mute y medidor.
- **Biblioteca de plugins automatica**: al arrancar escanea sola los VST3
  instalados (solo mira los nuevos) y los muestra en una lista con buscador.
  Se inserta un plugin con doble clic (en el canal seleccionado) o
  **arrastrandolo** hasta un canal.
- **Routing libre** desde el propio canal (botones `IN` y `OUT`) o desde la
  pestana **PATCH**, con dos matrices al estilo Dante Controller / Reaper:
  entradas de la interfaz -> canales, y canales -> salidas de la interfaz.
  Un canal puede ir a varias salidas a la vez.
- **Sesiones**: guardar y abrir (`.avbrack`) desde **SETUP** o con el boton
  GUARDAR. Ademas se autoguarda cada minuto y al cerrar, y se recupera la
  ultima sesion al abrir (con copia de seguridad `.bak`).
- Abrir la interfaz de cada plugin, bypass, subir, bajar y quitar
  (clic derecho sobre un plugin de la cadena).
- Eleccion de dispositivo de audio, frecuencia y buffer.

Limitaciones conocidas: todo el audio se procesa en un solo hilo (con muchos
plugins pesados puede subir el uso de CPU); el bypass corta sin fundido; no hay
escenas/snapshots todavia. Los canales de la interfaz deben estar activados de
forma contigua (`SETUP > Activar todos los canales de la interfaz`).

## Como obtener el .exe (sin instalar nada en tu PC)

1. Crea una cuenta gratuita en https://github.com
2. Crea un repositorio nuevo (boton **New**). Al crearlo, en "Add a license"
   elige **GNU Affero General Public License v3.0**.
3. Sube el contenido de esta carpeta al repositorio. En la pagina del
   repositorio: **Add file > Upload files** y arrastra todo el contenido,
   incluida la carpeta `.github`.
4. Ve a la pestana **Actions**. Si GitHub pide activarlas, acepta. La
   compilacion arranca sola con cada cambio (tarda unos 10-15 minutos).
5. Cuando termine con un check verde, entra en esa ejecucion y, abajo, en
   **Artifacts**, descarga `AVBLiveRack-windows-x64`. Dentro esta el
   `AVBLiveRack.exe`.

Si la ejecucion falla (aspa roja), abre el paso que fallo, copia el texto del
error y pasaselo a quien te ayuda con el codigo.

### Versiones publicadas (opcional)

Si creas una "etiqueta" que empiece por `v` (por ejemplo `v0.2.0`), el .exe se
publica ademas en la seccion **Releases** del repositorio, con un enlace de
descarga permanente.

## Primer uso

1. Abre `AVBLiveRack.exe`. Windows puede avisar de "editor desconocido": el
   programa no esta firmado. Elige **Mas informacion > Ejecutar de todas formas**.
2. **SETUP**: elige tu interfaz de audio, la frecuencia y el buffer, y pulsa
   **Activar todos los canales de la interfaz**. Elige cuantos canales quieres
   (16, 32, ... 128).
3. **MEZCLA**: los canales se agrupan en capas de 16 (botones a la izquierda).
   Pulsa un canal para seleccionarlo; arrastra un plugin de la biblioteca de la
   derecha hasta el, o haz doble clic para ponerlo en el canal seleccionado.
4. Clic en un plugin de la cadena: abre su interfaz. Clic en el punto de su
   izquierda: bypass. Clic derecho: subir, bajar, quitar.
5. `IN` / `OUT` de cada canal, o la pestana **PATCH**, para el routing. Por
   defecto el canal N toma la entrada N y vuelve por la salida N.
6. El nombre del canal seleccionado (arriba a la izquierda) se cambia con doble
   clic.

## ASIO (Dante Virtual Soundcard, interfaces MADI...)

Sin ASIO el programa usa los controladores normales de Windows, suficientes
para probar pero limitados en numero de canales. Para usar controladores ASIO
(necesario para 64-128 canales):

1. Descarga el SDK de ASIO en https://www.steinberg.net/asiosdk
   (licencia doble; para este proyecto abierto se usa la opcion GPLv3).
2. Descomprimelo y sube su contenido a `third_party/asiosdk/` en tu
   repositorio (debe existir `third_party/asiosdk/common/iasiodrv.h`).
3. GitHub vuelve a compilar y el nuevo .exe incluye ASIO.

Un controlador ASIO solo lo puede abrir un programa a la vez: si Reaper y
AVBLiveRack deben funcionar a la vez, cada uno necesita su propio dispositivo
o su propia ruta de audio.

## Hoja de ruta

- [x] Fase 1 (parte): varios canales, routing, guardar y cargar sesiones.
- [ ] Fase 1: escenas/snapshots.
- [ ] Fase 2: control por MIDI y OSC (cambio de escena desde la mesa).
- [ ] Fase 3: motor sin ventana en un PC servidor + control remoto por red.

## Licencia

El programa usa JUCE (AGPLv3), por lo que se distribuye bajo
**GNU Affero General Public License v3.0**.
