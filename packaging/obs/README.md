# Package sources for Linux

The [openSUSE Build Service](https://build.opensuse.org) builds Freelight for Ubuntu, Debian, Fedora, openSUSE and Arch from the files here. Whoever adds
its package source gets updates like those of every other program.

| File | What for |
|---|---|
| `_service` | the only file that is at the Build Service itself: fetches the last release from GitHub, with the files below |
| `freelight.spec` | Fedora, openSUSE |
| `freelight.dsc`, `debian.*` | Ubuntu, Debian |
| `PKGBUILD`, `freelight.install` | Arch, and the AUR (there with the real checksum instead of `SKIP`) |
| `project.xml` | the distributions it is built for |
| `check.sh` | writes a new version into all of them: `packaging/obs/check.sh 1.3.0`. Without one it only looks, as the build on GitHub does |

## Setting it up, once

1. An account at the Build Service, `naturian`. Project `home:naturian`: under *Meta* put what is in `project.xml`.
2. A package `freelight` in it, with the file `_service`. For 1.2.0, which did not have this folder yet, take `main` instead of the `@PARENT_TAG@` in
   `revision`, and change it back before the next release.
3. Under *Tokens* one for the operation *runservice*, for this project and package. It goes to GitHub as the secret `OBS_TOKEN` (Settings → Secrets and
   variables → Actions). `.github/workflows/obs.yml` then tells the Build Service about every release.

A new Ubuntu or Fedora: one more line in `project.xml` and under *Meta*.
