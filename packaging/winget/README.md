# WinGet

Manifests for submitting the package to [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs).
The package is not in the public catalog yet. Once a pull request with these files is
accepted, it can be installed with:

```
winget install Krysztofczyk.ClaudeProfiles
```

## Validate

```powershell
winget validate --manifest packaging\winget\1.0.3
```

To test the installation from local manifests, enable developer mode and run
`winget settings --enable LocalManifestFiles` first:

```powershell
winget install --manifest packaging\winget\1.0.3
```

## Add a version

Copy the directory of the previous version and change `PackageVersion`, `InstallerUrl`,
`InstallerSha256`, `ReleaseDate` and `ReleaseNotesUrl`. Take the checksum from
`SHA256SUMS.txt` in the published release, not from a local build.

Submit the files in a fork of `winget-pkgs` under
`manifests/k/Krysztofczyk/ClaudeProfiles/<version>/` and open a pull request.

## Why `portable`

The release is a single `.exe` without an installer. WinGet copies it to its own directory
and adds the `claude-profiles` command. `winget uninstall` removes both. A portable
installation does not create a desktop or Start menu shortcut. For a shortcut, build from
source and use `install.cmd`.
