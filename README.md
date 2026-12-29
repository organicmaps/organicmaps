<p align="center">
  <img src="iphone/Maps/Resources/Images.xcassets/LaunchScreen/DirtRoamLaunchMark.imageset/DirtRoamLaunchMark.svg" width="84" height="84" alt="">
</p>

# DirtRoam

DirtRoam es una app de mapas y navegación para recorridos 4×4. En el iPhone puedes trazar una ruta, importar un GPX y recorrerlo punto por punto antes de salir. Durante el trayecto puedes grabar tu recorrido y marcar un vado, un portón o un desvío para reconocerlo cuando vuelvas.

**DirtRoam es un fork independiente de [Organic Maps Project](https://organicmaps.app/).** Agradecemos a quienes desarrollaron el [proyecto original](https://github.com/organicmaps/organicmaps), del que provienen el motor cartográfico, el cálculo de rutas y la base de los mapas sin conexión.

## Explorar una ruta

1. En **Mis rutas**, elige **Importar GPX** para abrir un archivo o **Crear ruta** para colocar puntos en el mapa.
2. Abre la ficha para consultar el trazo, la distancia, el ascenso, los puntos guardados y el perfil de elevación cuando haya datos.
3. Toca **Ver en el mapa**. En la vista previa, **Avanzar** recorre el trazo hasta el siguiente punto. El tramo pendiente se ve en naranja y el recorrido lleva una línea punteada. Puedes detenerte con **Pausa** o al mover el mapa.
4. Toca **Mapa → Iniciar ruta** y elige el sentido de navegación. La **X** quita la selección del mapa y conserva la ruta en tu biblioteca.

## En el camino

| Control | Uso |
| --- | --- |
| **Capas** | Consulta el mapa topográfico, las curvas de nivel y el relieve. Las capas de clima requieren conexión. |
| **Marcar** | Guarda un punto con su tipo, nombre y nota. Puedes registrar la dificultad y, en un vado, la profundidad observada en centímetros. |
| **Puntos** | Edita o elimina marcadores y filtra los que quieres ver por ruta. |
| **Grabar** | Inicia, pausa y guarda tu recorrido. |
| **Ajustes** | Configura el vehículo, calibra la inclinación del teléfono y administra los mapas sin conexión. |

Puedes consultar el mapa en línea sin descargar la región. Para usarla sin señal, descárgala antes de salir desde **Ajustes → Mapas sin conexión**. El GPX contiene el trazo. La cartografía de la zona se descarga por separado.

## Ejecutar en iPhone

El desarrollo de DirtRoam se concentra en iOS. El repositorio también conserva los clientes de Android y escritorio del proyecto original.

1. Sigue la [guía de compilación](docs/INSTALL.md) para obtener el código y sus dependencias.
2. En la raíz del repositorio ejecuta `tools/unix/dirtroam-ios-check.sh` para revisar la configuración local.
3. Abre `xcode/omim.xcworkspace` en Xcode, selecciona el esquema `OMaps` en **Debug** y elige un simulador de iPhone.
4. Usa la [guía de pruebas de iPhone y CarPlay](docs/dirtroam/README.md) para revisar el mapa, los puntos y la elevación. El [GPX de ejemplo](docs/dirtroam/simulacion.gpx) contiene un recorrido sintético para el simulador.

La integración con CarPlay está en desarrollo. La vista previa del iPhone permite revisar un recorrido. La prueba en un vehículo queda pendiente con un perfil de firma autorizado.

## Desarrollo

- [Estructura del repositorio](docs/STRUCTURE.md)
- [Cómo contribuir](docs/CONTRIBUTING.md)
- [Prioridades de desarrollo](docs/ROADMAP.md)
- [Reportar un problema de DirtRoam](https://github.com/SeaWar741/DirtRoam/issues)

## Créditos y licencias

En la app, abre **Ajustes → Créditos y licencias** para consultar el origen del código, los proveedores de mapas y clima y los avisos de terceros.

- **Código base.** [Organic Maps Project](https://organicmaps.app/) y sus [colaboradores](CONTRIBUTORS). Este fork conserva los reconocimientos del [aviso original](NOTICE).
- **Cartografía.** [© OpenStreetMap contributors](https://www.openstreetmap.org/copyright). El mapa topográfico en línea utiliza [OpenTopoMap](https://opentopomap.org/about) y datos de elevación SRTM.
- **Clima y elevación.** [Open-Meteo](https://open-meteo.com/) y [RainViewer](https://www.rainviewer.com/) aportan datos para las capas en línea.
- **Código y dependencias.** Consulta la [licencia Apache 2.0](LICENSE), los [avisos de terceros](data/copyright.html) y las [licencias incluidas](LICENSES/).
- **Mapas y terreno.** Los archivos binarios de mapas y relieve tienen [condiciones de uso propias](DATA_LICENSE.txt).
