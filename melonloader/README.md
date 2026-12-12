# hpsInternalMenu MelonLoader port

This is the managed port target for MelonLoader CoreCLR. The native injector
build remains separate and is not replaced by this project.

Build after the game has generated its MelonLoader assemblies:

```powershell
dotnet build melonloader\hpsInternalMenu.MelonLoader.csproj -c Release
```

The first port milestone is the guarded menu/module lifecycle. Game-specific
IL2CPP resolvers are added one module at a time so a missing method disables
only that module and reports a short failure reason.
