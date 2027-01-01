import base64, json, struct, zlib, pathlib, shutil
root = pathlib.Path('fuzz/corpus')
(root/'world').mkdir(parents=True, exist_ok=True); (root/'model').mkdir(parents=True, exist_ok=True)
for name in ('cove', 'tarn', 'jetty', 'splash', 'harbour'):
    shutil.copy(f'examples/{name}.json', root/'world'/f'{name}.json')
(root/'world'/'small.json').write_text(json.dumps({'camera':[0,2,8],'landscape':False,'tick':5,'entities':{
  'b':{'kind':'boat','position':[1,0,0],'velocity':[1,0,0]},'w':{'kind':'woodland','position':[0,0,-30],'scale':9},
  'i':{'kind':'island','position':[9,0,-20]},'t':{'kind':'tower','position':[-4,0,-9],'color':[1,0.5,0.5]},
  'p':{'kind':'pine','position':[2,0,-5],'scale':3},'r':{'kind':'rock','position':[0,0,-3]},'x':{'kind':'box','position':[0,1,-2]}}}))
pos = struct.pack('<9f', -0.6,0,0, 0.6,0,0, 0,1.4,0)
uv = struct.pack('<6f', 0,0, 1,0, 0.5,1)
nrm = struct.pack('<9f', 0,0,1, 0,0,1, 0,0,1)
idx = struct.pack('<3H', 0,1,2) + b'\0\0'
data = pos + nrm + uv + idx
def chunk(k, p): return struct.pack('>I', len(p)) + k + p + struct.pack('>I', zlib.crc32(k+p) & 0xffffffff)
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', 2,2,8,6,0,0,0)) + chunk(b'IDAT', zlib.compress((b'\0' + bytes([255,220,150,255,80,180,90,0]))*2)) + chunk(b'IEND', b'')
gltf = {'asset':{'version':'2.0'},'scene':0,'scenes':[{'nodes':[0]}],
  'nodes':[{'children':[1],'translation':[0,1,0],'rotation':[0,0.38,0,0.92]},{'name':'Flag','mesh':0,'scale':[2,1,1]}],
  'buffers':[{'byteLength':len(data)}],
  'bufferViews':[{'buffer':0,'byteLength':36},{'buffer':0,'byteOffset':36,'byteLength':36},{'buffer':0,'byteOffset':72,'byteLength':24},{'buffer':0,'byteOffset':96,'byteLength':6}],
  'accessors':[{'bufferView':0,'componentType':5126,'count':3,'type':'VEC3','min':[-0.6,0,0],'max':[0.6,1.4,0]},
               {'bufferView':1,'componentType':5126,'count':3,'type':'VEC3'},
               {'bufferView':2,'componentType':5126,'count':3,'type':'VEC2'},
               {'bufferView':3,'componentType':5123,'count':3,'type':'SCALAR'}],
  'images':[{'uri':'data:image/png;base64,'+base64.b64encode(png).decode()}],'textures':[{'source':0}],
  'materials':[{'alphaMode':'MASK','doubleSided':True,'normalTexture':{'index':0},'pbrMetallicRoughness':{'baseColorTexture':{'index':0},'metallicRoughnessTexture':{'index':0},'metallicFactor':0}}],
  'meshes':[{'primitives':[{'attributes':{'POSITION':0,'NORMAL':1,'TEXCOORD_0':2},'indices':3,'material':0}]}]}
embedded = dict(gltf, buffers=[{'byteLength':len(data),'uri':'data:application/octet-stream;base64,'+base64.b64encode(data).decode()}])
(root/'model'/'embedded.gltf').write_text(json.dumps(embedded))
header = json.dumps(gltf).encode(); header += b' ' * (-len(header) % 4)
binary = struct.pack('<4sIII4s', b'glTF', 2, 28+len(header)+len(data), len(header), b'JSON') + header + struct.pack('<I4s', len(data), b'BIN\0') + data
(root/'model'/'textured.glb').write_bytes(binary)
plain = {'asset':{'version':'2.0'},'nodes':[{'mesh':0}],'buffers':[{'byteLength':36,'uri':'data:application/octet-stream;base64,'+base64.b64encode(pos).decode()}],
  'bufferViews':[{'buffer':0,'byteLength':36}],'accessors':[{'bufferView':0,'componentType':5126,'count':3,'type':'VEC3'}],'meshes':[{'primitives':[{'attributes':{'POSITION':0}}]}]}
(root/'model'/'minimal.gltf').write_text(json.dumps(plain))
print('seeded', len(list(root.rglob('*.*'))))
