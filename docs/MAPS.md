# Opening offline maps and terrain

Open an official Organic Maps map (`.mwm`) or terrain block (`.twm`) from a
file manager or messenger. Choose **Open with → Organic Maps**. On iPhone or
iPad, you can also use the share sheet in Files. On Windows, if the app is
missing from the list, choose another app and select `OrganicMaps.exe`.

Organic Maps checks the file against its map and terrain catalogs and copies it
into map storage. You can disconnect the source drive after import. You can
select several files together if your file manager supports it. Some apps send
each file separately, so you may see more than one result. If one file fails,
the others can still be imported. Canceling keeps files already installed.

- Maps work without terrain. You can import terrain before its map or keep a
  block that has no matching region
- To free space, choose **Remove terrain without maps** in the map downloader.
  Terrain needed by an installed map is kept. Once you install a covering map,
  removing the last map that uses that block can remove its terrain too
- On Android, if the first launch asks for the world overview, open
  `World.mwm` and `WorldCoasts.mwm`. Both files are required for offline setup.
  Wait for the current import or download to finish before opening more files

## If Organic Maps is missing from Share on Android

Try tapping the attachment to open it. You can also save it to Downloads
and open it from the file manager. Keep the `.mwm` or `.twm` extension.

When a sender labels an attachment as generic binary data
(`application/octet-stream`), Android's **Share** action won't offer Organic
Maps. This can affect **Share File** in Telegram, sharing from Signal's media
overview and **Send file** in Nextcloud. **Open with** can still work for the
same attachment. The available actions depend on the app and Android version.

## If the file doesn't match

Get files for the version of map data supported by your installed app.
[Map mirrors](https://cdn.organicmaps.app/) may offer several dated releases.
A renamed file can work if the contents match.

- **Older map** — get the map for the date shown in the message
- **Newer map or file format** — check for an update where you installed Organic Maps
- **Terrain mismatch** — get a matching terrain block. Terrain revisions are
  independent of map dates, and the file alone may not reveal its revision
- **Verification failed** — obtain a complete copy. Custom maps, patches and
  archives cannot be installed this way

## Generating maps

See the [map generator instructions](../tools/python/maps_generator/README.md).
