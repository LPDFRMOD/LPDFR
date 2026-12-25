# The live road on the website

`../drive.js` and `../cars.glb` are built files. This is what they are built from:

- `drive.js`: the scene (the road, the lights and the camera for each part of the page)
- `liveries.js`: the patrol car's paint for each of the 16 agencies: stripes, badges and lettering, drawn by us after the game's liveries. No game file is in it.
- `words.js`: the lettering as outlines, made by `words.mjs` from open fonts
- `car.py`: the two cars, modelled by a Blender script. They are our own, not the game's.

## Building

Needs Node.js, and Blender 4.0 if you change the cars. In an empty folder outside the repository:

```
npm install three@0.188 esbuild@0.28 gltfpack@1.3
```

**The scene**, after a change to `drive.js` (`REPO` is where this repository is, `NODE_PATH` the `node_modules` folder you just got):

```
NODE_PATH=$PWD/node_modules npx esbuild REPO/docs/site/src/drive.js --bundle --minify --format=esm --target=es2021 --legal-comments=eof --outfile=REPO/docs/site/drive.js
```

**The lettering**, after a change to `words.mjs` (build the scene again afterwards):

```
npm install fontkit wawoff2 @fontsource-variable/{archivo,saira,jost,lora,libre-bodoni} @fontsource/{arvo,barlow,barlow-semi-condensed,kaushan-script,chakra-petch,courgette}
node words.mjs node_modules words.js
```

**The cars**, after a change to `car.py`:

```
blender -b --factory-startup -P REPO/docs/site/src/car.py -- car.glb
npx gltfpack -i car.glb -o REPO/docs/site/cars.glb -cc -kn -km -kv -vp 14 -vn 10 -vtf
```

The part names (`police_...`, `coupe_...`) matter: the scene finds the lamps, wheels, plates and the laptop by them.

To look at the page, serve the `docs` folder (`python -m http.server -d docs`): opened as a file, a browser won't load the scene.

## Licences

The scene, the paint and the cars are under this repository's GPL. The outlines in `words.js` come from Archivo, Saira, Jost, Lora, Libre Bodoni, Arvo, Barlow,
Barlow Semi Condensed, Kaushan Script, Chakra Petch and Courgette, all under the [SIL Open Font License 1.1](https://openfontlicense.org). The built `drive.js` contains [three.js](https://github.com/mrdoob/three.js), MIT licence,
Copyright 2010-2026 three.js authors:

> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the
> "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish,
> distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
> following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
> Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
> MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
> CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE
> OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
