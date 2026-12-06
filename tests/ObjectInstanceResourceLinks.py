"""Built bundles reference the verified model and complete license notices."""
import hashlib
import json
import os
from pathlib import Path
import sys

source,destination=map(Path,sys.argv[1:3])
model=json.loads((source/'model.json').read_text())
names={'model.json','provenance.json','YOLACT-LICENSE.txt','NCNN-LICENSE.txt','NOTICE.txt',
       model['parameters']['path'],model['weights']['path']}
for name in names:
    left,right=source/name,destination/name
    assert left.is_file() and right.is_file() and os.path.samefile(left,right),name
for field in ('parameters','weights'):
    with (destination/model[field]['path']).open('rb') as stream:
        assert hashlib.file_digest(stream,'sha256').hexdigest()==model[field]['sha256'],field
print('OBJECT_INSTANCE_RESOURCE_LINKS_OK')
