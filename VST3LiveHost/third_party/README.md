# third_party

Carpeta para dependencias externas opcionales.

## ASIO (opcional)

Para que el programa pueda usar controladores ASIO (por ejemplo
Dante Virtual Soundcard o una interfaz MADI), copia aqui el SDK de ASIO de
Steinberg para que quede asi:

    third_party/asiosdk/common/iasiodrv.h
    third_party/asiosdk/common/asio.h
    third_party/asiosdk/LICENSE.txt
    ...

El SDK se descarga de la pagina oficial: https://www.steinberg.net/asiosdk

Desde 2025 Steinberg ofrece el SDK con licencia doble (propietaria o GPLv3).
Este proyecto es de codigo abierto, asi que usa la opcion GPLv3. Conserva el
archivo LICENSE.txt del SDK junto a el.

Si la carpeta `asiosdk` no existe, el programa se compila igualmente, sin ASIO.
