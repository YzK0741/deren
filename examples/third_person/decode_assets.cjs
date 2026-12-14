// Decode only the supplied asset's geometry views and the top mip of its KTX2 textures.
// The transcoder ships as a CommonJS script inside an ES module package.
const fs = require('node:fs');
const path = require('node:path');
const { createRequire } = require('node:module');

async function decode() {
    const [tools, directory, ...textures] = process.argv.slice(2);
    const modules = createRequire(path.resolve(tools, 'package.json'));
    const { MeshoptDecoder } = modules('meshoptimizer');
    await MeshoptDecoder.ready;
    const { viewList, input } = JSON.parse(fs.readFileSync(path.join(directory, 'decode.json'), 'utf8'));
    const source = input ? fs.readFileSync(input) : null;
    const offset = source ? 28 + source.readUInt32LE(12) : 0;
    for (const [i, view] of viewList.entries()) {
        const { count, byteStride, byteOffset = 0, byteLength, mode, filter } = view;
        if (view.buffer !== 0 || count * byteStride > 64 * 1024 * 1024 ||
            offset + byteOffset + byteLength > source.length) throw Error('Invalid meshopt view');
        const target = new Uint8Array(count * byteStride);
        MeshoptDecoder.decodeGltfBuffer(target, count, byteStride,
            source.subarray(offset + byteOffset, offset + byteOffset + byteLength), mode, filter);
        fs.writeFileSync(path.join(directory, i + '.bin'), target);
    }

    const basis = path.join(tools, 'node_modules/three/examples/jsm/libs/basis/basis_transcoder');
    const loader = path.join(directory, 'basis_transcoder.cjs');
    fs.copyFileSync(basis + '.js', loader);
    const transcoder = await require(loader)({ wasmBinary: fs.readFileSync(basis + '.wasm') });
    transcoder.initializeBasis();
    for (const [i, texture] of textures.entries()) {
        const file = new transcoder.KTX2File(new Uint8Array(fs.readFileSync(texture)));
        try {
            if (!file.isValid() || !file.startTranscoding()) throw Error('Invalid KTX2: ' + texture);
            const rgba32 = 13;
            const pixels = new Uint8Array(file.getImageTranscodedSizeInBytes(0, 0, 0, rgba32));
            if (!file.transcodeImage(pixels, 0, 0, 0, rgba32, 0, -1, -1)) {
                throw Error('Cannot transcode ' + texture);
            }
            fs.writeFileSync(path.join(directory, i + '.rgba'), pixels);
        } finally {
            file.close();
            file.delete();
        }
    }
}

decode().catch(error => { console.error(error); process.exitCode = 1; });
