# AVBLiveRack

Rack de plugins VST3 de codigo abierto para sonido en directo en Windows.
Pensado para convivir con REAPER y procesar cadenas de plugins de hasta 128
canales, localmente o, en futuras versiones, en un PC servidor conectado por
Dante o MADI.

> **Estado: version 0.2.** Interfaz inspirada en racks de directo. Todavia no
> hay escenas ni control remoto.

## Funciones de la version 0.2

- Hasta 128 canales, mono o estereo, con hasta 10 plugins por canal.
- Biblioteca automatica de plugins VST3.
- Routing libre desde la interfaz y desde la pestana PATCH.
- Guardado, carga y autoguardado de sesiones.
- Interfaz de plugins, bypass y ordenacion de la cadena.
- Seleccion de dispositivo de audio, frecuencia y buffer.

## Descargar AVBLiveRack para Windows

Cada compilacion correcta de GitHub Actions publica el ejecutable como
artefacto:

1. Abre la pestana **Actions** del repositorio.
2. Entra en la ejecucion **Compilar para Windows** que tenga el check verde.
3. En **Artifacts**, descarga **AVBLiveRack-windows-x64**.
4. Descomprime el ZIP y ejecuta AVBLiveRack.exe.

El artefacto se conserva durante 30 dias. Las versiones creadas con una etiqueta
que empiece por v tambien se publican en **Releases**.

## Primer uso

1. Abre AVBLiveRack.exe. Windows puede mostrar un aviso de editor no
   identificado porque el ejecutable no esta firmado.
2. En SETUP, selecciona el dispositivo, frecuencia y buffer.
3. Activa los canales disponibles de la interfaz.
4. Inserta plugins VST3 desde la biblioteca.
5. Configura las entradas y salidas desde IN, OUT o PATCH.

## ASIO y Dante Virtual Soundcard

El repositorio incluye el SDK ASIO de Steinberg en ASIOSDK/common y
ASIOSDK/host. CMake ahora detecta esa ubicacion y activa JUCE_ASIO
automaticamente cuando encuentra iasiodrv.h.

La compilacion de Windows debe mostrar en el registro de CMake:
ASIO SDK encontrado: .../ASIOSDK/common.

Que el ejecutable compile con soporte ASIO no garantiza por si solo la
compatibilidad con DVS. Hay que comprobar en el PC que DVS aparece como
dispositivo ASIO, que se pueden abrir sus canales y que la latencia y el audio
son estables. Un mismo dispositivo ASIO normalmente no puede ser abierto
simultaneamente por REAPER y AVBLiveRack.

## Pruebas pendientes antes de directo

- Comprobar enumeracion ASIO y DVS en Windows.
- Probar 48 kHz y buffers de 64, 128 y 256 muestras.
- Medir latencia y estabilidad con 32, 50, 64 y 128 canales.
- Probar cadenas VST3 reales y recuperar sesiones.
- Verificar que no hay cortes, bloqueos ni picos de CPU.

## Licencia

El programa usa JUCE. Consulta la licencia y las condiciones de distribucion
incluidas en el repositorio y en la documentacion de JUCE.
