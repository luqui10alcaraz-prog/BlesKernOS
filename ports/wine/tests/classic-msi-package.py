#!/usr/bin/env python3
"""Build the registry-only MSI for classic-msi.c with Windows Python 3.11."""
import argparse
from pathlib import Path

import msilib
from msilib import schema, sequence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('use a new output file')

    add = msilib.add_data
    product = '{4325042B-AD77-4E6F-A6D3-614477F14C6F}'
    db = msilib.init_database(
        str(args.output), schema, 'BlesKernOS MSI Probe', product, '1.0.0', 'BlesKernOS')
    summary = db.GetSummaryInformation(5)
    summary.SetProperty(msilib.PID_TEMPLATE, 'Intel;1033')
    summary.SetProperty(msilib.PID_PAGECOUNT, 100)
    summary.SetProperty(msilib.PID_WORDCOUNT, 0)
    summary.Persist()
    add(db, 'Directory', [('TARGETDIR', None, 'SourceDir')])
    add(db, 'Feature', [('Probe', None, 'Probe', None, 1, 1, None, 0)])
    add(db, 'Component', [
        ('Marker', '{6A0B7A88-0AC0-4437-AF54-A9DFC3378928}', 'TARGETDIR', 4, None, 'Marker')])
    add(db, 'FeatureComponents', [('Probe', 'Marker')])
    add(db, 'Registry', [
        ('Marker', 1, r'Software\BlesKernOS\ClassicMsiProbe', 'Marker', 'installed', 'Marker')])
    actions = {
        'CostInitialize', 'FileCost', 'CostFinalize', 'InstallValidate',
        'InstallInitialize', 'ProcessComponents', 'UnpublishFeatures',
        'RemoveRegistryValues', 'WriteRegistryValues', 'RegisterProduct',
        'PublishFeatures', 'PublishProduct', 'InstallFinalize',
    }
    add(db, 'InstallExecuteSequence',
        [row for row in sequence.InstallExecuteSequence if row[0] in actions])
    db.Commit()


if __name__ == '__main__':
    main()
