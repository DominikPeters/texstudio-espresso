#!/usr/bin/env python3
"""Prepare the locked Sparkle framework and sign per-architecture update feeds."""
import argparse
import base64
import json
import os
from pathlib import Path
import plistlib
import re
import secrets
import shutil
import subprocess
import tarfile
import xml.etree.ElementTree as ET

from common import ROOT, sha256
from product_release import macos_bundle_version

RELEASES = 'https://github.com/DominikPeters/texstudio-espresso/releases'
SPARKLE = 'http://www.andymatuschak.org/xml-namespaces/sparkle'
FRAMEWORK = Path('Contents/Frameworks/Sparkle.framework')
NOTICE = Path('Contents/Resources/Sparkle-LICENSE')
ARCHITECTURES = ('arm64', 'x86_64')
ET.register_namespace('sparkle', SPARKLE)


def lock():
    return json.loads((ROOT / 'native/sparkle.lock.json').read_text())


def feed_name(arch):
    if arch not in ARCHITECTURES:
        raise ValueError(f'No TeXstudio Espresso macOS package for {arch}')
    return f'appcast-macos-{arch}.xml'


def fetch(directory, cache):
    from source_release import fetch_record
    cache.mkdir(parents=True, exist_ok=True)
    archive = fetch_record({'name': 'Sparkle distribution', **lock()['binary']}, cache, True)
    directory.mkdir(parents=True, exist_ok=False)
    with tarfile.open(archive) as package:
        members = [m for m in package.getmembers()
                   if m.name.removeprefix('./').startswith('Sparkle.framework/')
                   or m.name.removeprefix('./') in ('bin/sign_update', 'LICENSE')]
        package.extractall(directory, members=members, filter='data')
    if not (directory / 'Sparkle.framework/Sparkle').is_file():
        raise ValueError('Missing framework in pinned Sparkle distribution')


def configure(app, plist, arch, public_key, license_file):
    if len(base64.b64decode(public_key, validate=True)) != 32:
        raise ValueError('SPARKLE_PUBLIC_KEY must be a base64-encoded Ed25519 public key')
    if not (app / FRAMEWORK / 'Sparkle').is_file():
        raise ValueError('Sparkle was not bundled by the macOS build')
    framework = plistlib.loads((app / FRAMEWORK / 'Resources/Info.plist').read_bytes())
    if framework['CFBundleShortVersionString'] != lock()['version']:
        raise ValueError('Bundled Sparkle version differs from its lock')
    shutil.copyfile(license_file, app / NOTICE)
    plist.update(SUFeedURL=f'{RELEASES}/latest/download/{feed_name(arch)}',
                 SUPublicEDKey=public_key, SUEnableAutomaticChecks=False,
                 SUAllowsAutomaticUpdates=False, SUEnableSystemProfiling=False,
                 SUVerifyUpdateBeforeExtraction=True, SURequireSignedFeed=True)


def appcast_fields(app):
    plist = plistlib.loads((app / 'Contents/Info.plist').read_bytes())
    if 'SUFeedURL' not in plist:
        return None
    if not (app / FRAMEWORK / 'Sparkle').is_file() or not (app / NOTICE).is_file():
        raise ValueError('Sparkle app is missing its framework or license')
    if not plist.get('SUVerifyUpdateBeforeExtraction') or not plist.get('SURequireSignedFeed'):
        raise ValueError('Sparkle must verify its feed and update before extraction')
    return {'feedUrl': plist['SUFeedURL'], 'publicKey': plist['SUPublicEDKey'],
            'bundleVersion': plist['CFBundleVersion']}


def public_key_from_seed(openssl, seed):
    # PKCS#8 wraps the raw Ed25519 seed for OpenSSL. No private key file is needed.
    der = subprocess.run([openssl, 'pkey', '-inform', 'DER', '-pubout', '-outform', 'DER'],
                         input=bytes.fromhex('302e020100300506032b657004220420') + seed,
                         capture_output=True, check=True).stdout
    prefix = bytes.fromhex('302a300506032b6570032100')
    if not der.startswith(prefix) or len(der) != len(prefix) + 32:
        raise ValueError('OpenSSL did not return an Ed25519 public key')
    return base64.b64encode(der[len(prefix):]).decode('ascii')


def generate_feed(dmg, output, signer, openssl, key):
    metadata_path = dmg.with_name(dmg.name + '.json')
    metadata = json.loads(metadata_path.read_text())
    app = metadata['app']
    tag, arch = app['productVersion'], app['architecture']
    fields = metadata['sparkle']
    if output.name != feed_name(arch) or fields['feedUrl'] != f'{RELEASES}/latest/download/{output.name}':
        raise ValueError('Appcast path disagrees with the bundled update URL')
    if dmg.name != f'texstudio-espresso-{tag}-macos-{arch}.dmg' or sha256(dmg) != metadata['sha256']:
        raise ValueError('Expected the verified disk image for this appcast')
    if fields['bundleVersion'] != macos_bundle_version(tag):
        raise ValueError('Disk image bundle version disagrees with its product version')

    seed = base64.b64decode(key, validate=True)
    if len(seed) != 32:
        raise ValueError('SPARKLE_PRIVATE_KEY must use the current 32-byte seed format')
    if public_key_from_seed(openssl, seed) != fields['publicKey']:
        raise ValueError('Sparkle signing key does not match the public key in the signed app')

    def sign(*args):
        # Keep the private key out of subprocess arguments and the inherited environment.
        return subprocess.run([signer, '--ed-key-file', '-', *args], input=key, text=True,
                              capture_output=True, check=True).stdout.strip()

    signature = sign('-p', dmg)
    if len(base64.b64decode(signature, validate=True)) != 64:
        raise ValueError('Sparkle returned an invalid archive signature')
    sign('--verify', dmg, signature)
    rss = ET.Element('rss', version='2.0')
    channel = ET.SubElement(rss, 'channel')
    ET.SubElement(channel, 'title').text = 'TeXstudio Espresso'
    item = ET.SubElement(channel, 'item')
    ET.SubElement(item, 'title').text = tag
    ET.SubElement(item, f'{{{SPARKLE}}}version').text = fields['bundleVersion']
    ET.SubElement(item, f'{{{SPARKLE}}}shortVersionString').text = tag
    minimum = metadata['runtimeRequirements']['minimumMacOSVersion']
    ET.SubElement(item, f'{{{SPARKLE}}}minimumSystemVersion').text = '.'.join((minimum.split('.') + ['0', '0'])[:3])
    download_url = f'{RELEASES}/download/{tag}/{dmg.name}'
    ET.SubElement(item, 'description').text = (
        f'<p><a href="{RELEASES}/tag/{tag}">Release notes</a> · '
        f'<a href="{download_url}">Download manually</a></p>')
    ET.SubElement(item, 'enclosure', {'url': download_url,
                  'length': str(dmg.stat().st_size), 'type': 'application/octet-stream',
                  f'{{{SPARKLE}}}edSignature': signature})
    ET.indent(rss)
    ET.ElementTree(rss).write(output, encoding='utf-8', xml_declaration=True)
    sign(output)
    sign('--verify', output)
    fields['appcastSha256'] = sha256(output)
    metadata_path.write_text(json.dumps(metadata, indent=2) + '\n')


def verify_feed(path, metadata, dmg, tag, arch):
    """Cross-check the signed feed produced by the macOS signing job."""
    fields = metadata['sparkle']
    if sha256(path) != fields.get('appcastSha256'):
        raise ValueError(f'Sparkle feed differs from the verified {arch} feed')
    item = ET.parse(path).find('./channel/item')
    if item is None or fields['feedUrl'] != f'{RELEASES}/latest/download/{feed_name(arch)}':
        raise ValueError(f'Missing Sparkle update for {arch}')
    enclosure = item.find('enclosure')
    if (fields['bundleVersion'] != macos_bundle_version(tag)
            or item.findtext(f'{{{SPARKLE}}}version') != fields['bundleVersion']
            or item.findtext(f'{{{SPARKLE}}}shortVersionString') != tag
            or enclosure is None or enclosure.get('url') != f'{RELEASES}/download/{tag}/{dmg.name}'
            or enclosure.get('length') != str(dmg.stat().st_size)
            or not re.fullmatch(r'[A-Za-z0-9+/]{86}==', enclosure.get(f'{{{SPARKLE}}}edSignature', ''))):
        raise ValueError(f'Sparkle update does not describe the verified {arch} disk image')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    prepare = commands.add_parser('fetch')
    prepare.add_argument('directory', type=Path)
    prepare.add_argument('--cache', type=Path, required=True)
    sign = commands.add_parser('sign-feed')
    sign.add_argument('--dmg', type=Path, required=True)
    sign.add_argument('--output', type=Path, required=True)
    sign.add_argument('--signer', type=Path, required=True)
    sign.add_argument('--openssl', type=Path, required=True)
    sign.add_argument('--test-key-file', type=Path)
    test_key = commands.add_parser('test-key')
    test_key.add_argument('--key-file', type=Path, required=True)
    test_key.add_argument('--openssl', type=Path, required=True)
    args = parser.parse_args()
    if args.command == 'fetch':
        fetch(args.directory, args.cache)
    elif args.command == 'test-key':
        seed = secrets.token_bytes(32)
        with os.fdopen(os.open(args.key_file, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), 'wb') as file:
            file.write(base64.b64encode(seed))
        print(public_key_from_seed(args.openssl, seed))
    else:
        key = (args.test_key_file.read_text().strip() if args.test_key_file
               else os.environ.pop('SPARKLE_PRIVATE_KEY', '').strip())
        if not key:
            parser.error('SPARKLE_PRIVATE_KEY is required for a signed update feed')
        generate_feed(args.dmg, args.output, args.signer, args.openssl, key)


if __name__ == '__main__':
    main()
