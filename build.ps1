# Builds a Wii program in Docker. Example: .\build.ps1 ge-wii
param(
    [string]$Project = 'ge-wii',
    [string]$Target = 'all'
)
docker run --rm --network none -v "${PSScriptRoot}:/work" -w "/work/$Project" devkitpro/devkitppc:latest make -j4 $Target
exit $LASTEXITCODE
