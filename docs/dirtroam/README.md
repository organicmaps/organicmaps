# DirtRoam para iPhone y CarPlay

DirtRoam es un fork independiente de [Organic Maps Project](https://organicmaps.app/). El [README principal](../../README.md) describe la app y reconoce al proyecto de origen. Los avisos y las fuentes de datos también están en **Ajustes → Créditos y licencias**.

Para probar la app, abre `xcode/omim.xcworkspace` y ejecuta el esquema `OMaps` en **Debug**. El nombre visible es DirtRoam. El esquema y el módulo de Swift conservan sus identificadores internos para mantener la compatibilidad con las pruebas.

## Preparación

Desde la raíz del repositorio, `tools/unix/dirtroam-ios-check.sh --devices` revisa las dependencias, Metal, las identidades de firma y los dispositivos visibles. El diagnóstico solo lee la configuración. El servicio de dispositivos de Xcode puede informar resultados diferentes dentro de un entorno con permisos limitados.

- En Xcode 27.3 el simulador de CarPlay requiere un iPhone físico por USB. Abre Device Hub, selecciona el iPhone y elige **Device → CarPlay Simulator**. El iPhone virtual sirve para probar la app de teléfono. Consulta las [notas de Xcode 27.3](https://developer.apple.com/documentation/xcode-release-notes/xcode-27_3-release-notes).
- Para un iPhone, selecciona tu equipo de Apple en **Signing & Capabilities** para la app y la extensión de widgets. Debug usa `com.seawar741.dirtroam.debug` como identificador provisional. Si ya existe, modifica `BUNDLE_IDENTIFIER` en el proyecto para cambiar también el prefijo del widget. La configuración de desarrollo del iPhone usa una firma propia del equipo seleccionado.
- Para usar el estéreo con un iPhone físico, configura el permiso de navegación en el App ID y un perfil compatible. Asigna `DirtRoam-CarPlay.entitlements` a `DIRTROAM_DEVICE_ENTITLEMENTS` en Debug y selecciona el perfil de la app. Consulta la [guía de Apple](https://developer.apple.com/documentation/carplay/preparing-your-ios-app-for-carplay-development). El widget debe conservar su propio perfil.
- La configuración Release aún conserva identificadores y servicios de origen. Antes de distribuir, revisa esos valores, los perfiles de firma y los avisos de terceros.

## Mapa del iPhone

Al acercarte a una zona sin cobertura local, el mapa del iPhone solicita imágenes a tile.openstreetmap.org. El servidor recibe los índices de las teselas que indican el área consultada. Se reutiliza una caché temporal en el dispositivo. La descarga de la región vectorial completa es opcional y se ofrece por separado. La preferencia de descarga automática empieza desactivada y se respetan los ajustes previos. Un proveedor XYZ personalizado guardado tiene prioridad.

La base estándar en línea tiene colores propios y carece de curvas de nivel. El mapa local usa el estilo de terreno de DirtRoam, con curvas y sombreado donde existan esos datos. Para navegar sin señal y para el mapa del coche, descarga la región antes de salir. Revisa la [política de teselas de OSM](https://operations.osmfoundation.org/policies/tiles/) y la capacidad del proveedor antes de distribuir una versión a mayor escala.

## Capas, terreno y altitud

- **Capas → Relieve** muestra sombras y curvas de nivel sin cambiar el ángulo ni el zoom. En línea usa OpenTopoMap hasta el nivel 17. Al acercar más, amplía esa imagen sin añadir detalle. Si falla una tesela, busca el mismo terreno en los dos niveles anteriores de la caché antes de recurrir al mapa estándar. En regiones descargadas usa los datos de terreno locales. En **Ver todas las capas** puedes ajustar cada fuente por separado.
- **Vista 3D** inclina la cámara. Para ver el relieve desde arriba, deja **Relieve** encendido y **Vista 3D** apagado. La navegación empieza en vista cenital por defecto. Puedes cambiarlo en **Ajustes → Preferencias → Perspectiva al navegar**.
- **Modelo 3D** abre una vista independiente de unos 960 m de lado alrededor del centro del mapa. Gira, acerca y cambia la escala vertical para examinar el terreno. Si faltan elevaciones locales, Debug permite consultar con autorización una cuadrícula de 81 muestras del [modelo de elevación de Open-Meteo](https://open-meteo.com/en/docs/elevation-api).
- **Capas de clima** usa una cuadrícula de nueve puntos del área visible. Consulta precipitación, viento, ráfagas o visibilidad. Puedes combinar precipitación con las otras variables. Al desplazarte a otra zona, vuelve a consultar. La hora corresponde al dato meteorológico.
- En Debug, **Radar de lluvia** muestra una captura reciente de RainViewer si hay cobertura. Usa la vista plana. El radar y las estimaciones se muestran por separado. La ausencia de cobertura no significa que esté despejado. Las consultas externas requieren conexión y comparten el área consultada con el proveedor. Revisa los términos de [Open-Meteo](https://open-meteo.com/en/terms) y [RainViewer](https://www.rainviewer.com/api.html) antes de distribuir.
- En el mapa normal, la altitud superior corresponde a la ubicación del iPhone. En **Vista previa**, corresponde a la posición de la flecha sobre el GPX cuando el archivo incluye alturas. Si pierde precisión, revisa la antigüedad de la última lectura. Esa lectura anterior solo se muestra como referencia. La altura del terreno en el centro del mapa y el perfil de un GPX pueden diferir de la altitud del teléfono.

## Vista previa de un GPX

1. Abre **Mis rutas → Importar GPX**, elige una ruta y toca **Ver en el mapa**. El trazo seleccionado se pinta de naranja sin cambiar el color guardado.
2. Revisa el nombre del siguiente waypoint y la distancia que falta siguiendo el trazo. La vista previa usa los puntos visibles asociados a la ruta que quedan a 100 m o menos de ella. Si no hay más puntos, indica el destino.
3. Toca **Avanzar**. La flecha sigue el GPX hasta la siguiente parada y el tramo recorrido queda punteado. Prueba **Pausa**, mueve el mapa y vuelve a tocar **Avanzar**. Con la opción de accesibilidad para reducir movimiento, el cambio es inmediato.
4. Toca una etiqueta al llegar para abrir el punto. Prueba la brújula para orientar la vista al norte y el botón de capas para revisar el terreno.
5. Toca **Mapa** para volver a la vista general. **Iniciar ruta** permite elegir el sentido. La **X** retira el trazo y conserva el GPX en **Mis rutas**. Los filtros de **Puntos** se mantienen por separado.

La vista previa mueve una flecha sobre el trazo guardado. El GPS, la grabación y la navegación real son independientes.

## Comprobar la navegación en el simulador de iPhone

- Abre **Puntos** y toca el pin con el signo +. La lista ocupa la pantalla y **Marcar punto** aparece a media altura. Cierra la tarjeta y regresa al mapa con la flecha. Repite desde un marcador guardado. **Ver en el mapa** debe centrar ese punto sin volver a abrir la tarjeta.
- Toca el nombre de una ciudad. En la tarjeta compacta deben verse el nombre y las acciones completas. Desliza hacia arriba para consultar coordenadas y **Abrir en otra aplicación**. Repite en horizontal y con texto grande.
- Mantén presionado el mapa. Prueba **Mostrar controles**. Repite la pulsación larga, toca un lugar y cierra la tarjeta. Deben volver las cinco pestañas, el indicador de altitud, **Marcar** y los controles laterales.
- Durante la ejecución en Xcode, elige **Simulate Location → Mexico City, Mexico**. Si la muestra incluye una altitud válida se identifica como simulada. Con coordenadas válidas y sin precisión vertical suficiente, debe aparecer **Sin altitud** después de caducar la lectura anterior. Tocar el botón de centrado mientras se busca la primera posición debe mantener la búsqueda activa.

## Pruebas en el iPhone

1. Abre **Mis rutas → Importar GPX** y selecciona un archivo. Comprueba la miniatura, la distancia, el perfil si tiene altitudes y el número de puntos. La ficha permite mostrar la ruta en el mapa e iniciarla en ambos sentidos.
2. En **Puntos**, verifica los grupos y los iconos. Los detalles muestran las coordenadas. En una ruta con más de doce marcadores, mueve el mapa y verifica que el total de la ficha se mantiene aunque solo quepan algunas etiquetas.
3. En Debug, prueba **Ajustes → CarPlay → Vista previa del recorrido**. El deslizador permite explorar el trazo y el perfil en el teléfono. La vista usa datos locales y no inicia una sesión de navegación. La posición en el dibujo es aproximada. Para comprobar las plantillas de Apple se necesita el simulador de CarPlay con un iPhone autorizado.
4. En **Ajustes → Mi vehículo** elige el modelo, las puertas y el marcador. Con el auto estacionado en terreno nivelado y el teléfono fijo en su soporte, abre **Ajustes → Inclinación**, elige la orientación y toca **Fijar cero aquí**. El teléfono puede estar inclinado. Verifica ambos ejes y repite la calibración si mueves el soporte. Usa un iPhone físico para probar los sensores.
5. En **Mis rutas**, toca **…** para ocultar el recorrido. Verifica que se conserva en la lista y que volver a mostrarlo restaura su visibilidad. Para probar el borrado usa solo un GPX de prueba. Comprueba que **Cancelar** no altera la colección.
6. Al importar un GPX de una sola ruta, se guarda una referencia que permite eliminar sus puntos juntos. Los puntos de GPX antiguos sin referencia se revisan manualmente. Se pueden seleccionar todos antes de confirmar. Los puntos compartidos por varias rutas y los puntos personales se conservan.
7. Comprueba los estilos día y noche en **Ajustes → Apariencia** y los avisos en **Ajustes → Créditos y licencias**. El enlace de atribución debe seguir visible al ocultar los controles del mapa.

## Prueba con el vehículo detenido o en el simulador de CarPlay

1. Abre un archivo GPX en el iPhone con DirtRoam. Si lo exportas desde Wikiloc, comparte el archivo GPX. Un enlace por sí solo aún no importa el trazo. Descarga la región y verifica la cobertura del relieve antes de desconectarte.
2. En CarPlay abre **Rutas**. Elige el trazo y un sentido. Si es la primera navegación, revisa en el teléfono el aviso de navegación con el vehículo estacionado y vuelve a elegir el sentido.
3. A más de 100 m del extremo elegido, se ofrece el acceso por carretera a ese punto. Al llegar, termina esa guía y vuelve a seleccionar el trazo. Dentro de 100 m, **Seguir trazo** o **Seguir al revés** activa el seguimiento de la geometría guardada. Un corte real en los datos termina la guía en ese punto. Los desniveles de la ficha corresponden al archivo, si incluye alturas.
4. Durante el seguimiento, toca **Altitud** para consultar la altura GPS. Si falta una lectura vertical reciente con precisión de 30 m o mejor, la app la marca como no disponible. Alterna entre rumbo arriba y norte fijo. Comprueba el acercamiento, el desplazamiento y el regreso a tu ubicación. Cambia día y noche y revisa las curvas de nivel donde haya datos. Al volver al iPhone se restaura la preferencia de relieve.
5. Elige **Marcar** y después **Vado**, **Portón**, **Obstáculo** o **Punto libre**. El punto corresponde al primer toque. La confirmación ofrece siete segundos para deshacer. Una ubicación de más de cinco segundos o con incertidumbre horizontal mayor de 30 m se rechaza. Comprueba la colección **Puntos de DirtRoam**.
6. Termina la guía y vuelve a abrir una ruta. Repite con GPS desactivado, con una ruta eliminada después de abrir el menú y con la conexión de CarPlay interrumpida. Comprueba que una navegación iniciada en el iPhone sigue bajo su control.

El archivo [simulacion.gpx](simulacion.gpx) contiene coordenadas y elevaciones artificiales para probar el perfil y el destino sin waypoints. Fija en el simulador la posición inicial en 19.3000, −99.2000 o la final en 19.3050, −99.1980. No lo uses para conducir.

## Alcance de esta versión

La dirección inversa recorre un archivo existente desde el extremo final. El iPhone ofrece selección de vehículo y mediciones de inclinación con el sensor del teléfono. El perfil de vehículo identifica el modelo y no cambia el cálculo de la ruta. Siguen pendientes el regreso por la huella recién recorrida desde cualquier punto, la importación de enlaces de Wikiloc sin archivo y la validación de CarPlay en hardware autorizado.
