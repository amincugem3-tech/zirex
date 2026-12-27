// Optional independent validation using KhronosGroup/glTF-Validator.
// npm install --no-save gltf-validator@2.0.0-dev.3.10
// node tests/validate_clips.cjs [directory containing hinge.glb and slider.glb]
const assert = require('node:assert/strict');
const fs = require('node:fs/promises');
const path = require('node:path');
const validator = require('gltf-validator');

async function validate(directory) {
    for (const name of ['hinge.glb', 'slider.glb']) {
        const bytes = await fs.readFile(path.join(directory, name));
        const report = await validator.validateBytes(new Uint8Array(bytes), {uri: name});
        const {issues, info} = report;
        assert.equal(issues.numErrors + issues.numWarnings, 0, JSON.stringify(issues.messages));
        assert.equal(info.version, '2.0');
        assert.equal(info.animationCount, 1);
        assert.equal(info.drawCallCount, 15);
        assert.equal(info.materialCount, 15);
        assert.ok(info.totalTriangleCount > 0);
        assert.ok(info.hasDefaultScene);
        assert.ok(info.resources.every(r => r.storage === 'glb'));
        console.log(name, report.validatorVersion, info.totalTriangleCount, 'triangles, validated');
    }
}
validate(process.argv[2] || path.join(__dirname, '..', 'examples')).catch(error => {
    console.error(error);
    process.exitCode = 1;
});
