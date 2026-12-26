"""Generate both native application targets from the runtime's portable.mk list."""
from io import BytesIO
import json
from pathlib import Path
import plistlib
import sys
from zipfile import ZipFile
from PIL import Image

runtime, *engine = sys.argv[1:]
if not engine or not all(Path(path).is_file() for path in engine):
    sys.exit('Restore the shared runtime before generating the Apple project')
output = Path('build')
assets = output / 'Assets.xcassets'
icons = assets / 'AppIcon.appiconset'
icons.mkdir(parents=True, exist_ok=True)
info = {'version': 1, 'author': 'xcode'}
(assets / 'Contents.json').write_text(json.dumps({'info': info}))
images = []
with ZipFile('hosts/linux-x86_64.zip') as pack:
    logo = Image.open(BytesIO(pack.read('logo-capybara.png'))).convert('RGBA')
for size in (16, 32, 128, 256, 512):
    for scale in (1, 2):
        pixels = size * scale
        name = f'mac-{size}@{scale}x.png'
        logo.resize((pixels, pixels), Image.Resampling.LANCZOS).save(icons / name)
        images.append(dict(idiom='mac', size=f'{size}x{size}', scale=f'{scale}x', filename=name))
background = Image.new('RGB', (1024, 1024), '#192331')
resized = logo.resize(background.size, Image.Resampling.LANCZOS)
background.paste(resized, mask=resized.getchannel('A'))
background.save(icons / 'ios.png')
images.append(dict(idiom='universal', platform='ios', size='1024x1024', filename='ios.png'))
(icons / 'Contents.json').write_text(json.dumps(dict(info=info, images=images)))

identity = 'org.ziranlang.zx'
metadata = dict(CFBundleIdentifier='$(PRODUCT_BUNDLE_IDENTIFIER)', CFBundleName='ZX Runner',
                CFBundleExecutable='$(EXECUTABLE_NAME)', CFBundlePackageType='APPL',
                CFBundleVersion='1', CFBundleShortVersionString='1.0',
                CFBundleDocumentTypes=[dict(CFBundleTypeName='ZX program', CFBundleTypeRole='Viewer',
                                            LSHandlerRank='Owner', LSItemContentTypes=[identity])],
                UTExportedTypeDeclarations=[dict(UTTypeIdentifier=identity, UTTypeConformsTo=['public.data'],
                    UTTypeDescription='ZX program', UTTypeTagSpecification={
                        'public.filename-extension': ['zx'],
                        'public.mime-type': ['application/x-ziran-bundle', 'application/vnd.ziran.zx']})])
targets = {}
for platform, version in [('macOS', '13.0'), ('iOS', '16.0')]:
    plist = output / (platform + '.plist')
    extra = dict(UILaunchScreen={}, LSSupportsOpeningDocumentsInPlace=True) if platform == 'iOS' else {}
    plist.write_bytes(plistlib.dumps(dict(metadata, **extra)))
    settings = dict(PRODUCT_BUNDLE_IDENTIFIER='org.ziranlang.runner', PRODUCT_NAME='ZX Runner',
                    INFOPLIST_FILE=str(plist), SWIFT_OBJC_BRIDGING_HEADER='native/console.h',
                    SWIFT_VERSION='5.0', GCC_C_LANGUAGE_STANDARD='c11',
                    GCC_PREPROCESSOR_DEFINITIONS='$(inherited) ZX_PORTABLE=1 _DARWIN_C_SOURCE=1',
                    HEADER_SEARCH_PATHS=[runtime + '/src', runtime + '/.deps/spec/src'],
                    ASSETCATALOG_COMPILER_APPICON_NAME='AppIcon')
    targets['Runner-' + platform] = dict(type='application', platform=platform,
        deploymentTarget=version, settings=settings,
        sources=[dict(path=p) for p in ['apple/Runner.swift', 'native/console.c', str(assets), *engine]],
        scheme=dict(gatherCoverageData=False))
Path('Runner.json').write_text(json.dumps(dict(name='Runner', targets=targets), indent=2))
