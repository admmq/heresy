;;; SPDX-License-Identifier: GPL-3.0-or-later
;;;
;;; The guix-ld service: install guix-ld where programs built for other
;;; GNU/Linux distributions expect the dynamic linker, and provide them with a
;;; set of libraries.

(define-module (heresy srvcs guix-ld)
  #:use-module ((gnu packages acl) #:select (acl))
  #:use-module ((gnu packages attr) #:select (attr))
  #:use-module ((gnu packages base) #:select (canonical-package glibc))
  #:use-module ((gnu packages bootstrap) #:select (glibc-dynamic-linker))
  #:use-module ((gnu packages compression) #:select (bzip2 xz zlib zstd))
  #:use-module ((gnu packages cross-base) #:select (cross-libc))
  #:use-module ((gnu packages crypto) #:select (libsodium))
  #:use-module ((gnu packages curl) #:select (curl))
  #:use-module ((gnu packages gcc) #:select (gcc))
  #:use-module ((gnu packages linux) #:select (util-linux))
  #:use-module ((gnu packages ssh) #:select (libssh))
  #:use-module ((gnu packages tls) #:select (openssl))
  #:use-module ((gnu packages xml) #:select (libxml2))
  #:use-module (gnu services)
  #:use-module ((gnu system pam) #:select (session-environment-service-type))
  #:use-module (guix build-system trivial)
  #:use-module (guix gexp)
  #:use-module (guix packages)
  #:use-module (guix records)
  #:use-module ((guix utils) #:select (%current-system
                                       gnu-triplet->nix-system))
  #:use-module (heresy pkgs guix-ld)
  #:use-module ((srfi srfi-1) #:select (concatenate))
  #:export (guix-ld-configuration
            guix-ld-configuration?
            guix-ld-configuration-guix-ld
            guix-ld-configuration-glibc
            guix-ld-configuration-libraries

            %guix-ld-default-libraries
            %guix-ld-profile-directory
            fhs-dynamic-linker
            %fhs-dynamic-linker
            guix-ld-libraries
            guix-ld-service-type))


;;;
;;; Where programs look for the dynamic linker.
;;;

(define (fhs-dynamic-linker system)
  "Return the file name of the dynamic linker that programs built for other
GNU/Linux distributions expect on SYSTEM, such as
\"/lib64/ld-linux-x86-64.so.2\" on \"x86_64-linux\"."
  (string-append (if (string-prefix? "x86_64-" system) "/lib64" "/lib")
                 "/" (basename (glibc-dynamic-linker system))))

(define (targeted-system system target)
  "Return the system type that SYSTEM and TARGET, as bound by 'let-system',
designate."
  (if target (gnu-triplet->nix-system target) system))

;; These depend on the system being built, which is not necessarily that of
;; the host.  They are strings: a 'let-system' that returns a 'file-append'
;; may lower to the wrong file, because of how lowering results are cached.

(define %fhs-dynamic-linker
  (let-system (system target)
    (fhs-dynamic-linker (targeted-system system target))))

(define %glibc-dynamic-linker
  ;; The dynamic linker relative to the glibc prefix, such as
  ;; "/lib/ld-linux-x86-64.so.2".
  (let-system (system target)
    (glibc-dynamic-linker (targeted-system system target))))


;;;
;;; Configuration.
;;;

;; Packages are linked against the glibc and libstdc++ of the toolchain, which
;; are not the 'glibc' and 'gcc' packages but variants of them: use these
;; rather than pull in other copies.

(define %toolchain-glibc
  (let-system (system target)
    (if target
        (cross-libc target)
        (parameterize ((%current-system system))
          (canonical-package glibc)))))

(define %toolchain-gcc
  (let-system (system target)
    (if target
        gcc
        (parameterize ((%current-system system))
          (canonical-package gcc)))))

(define %guix-ld-default-libraries
  ;; Libraries that programs built for other distributions commonly need:
  ;; those nix-ld provides by default, except systemd.
  (list zlib
        (list zstd "lib")
        (list %toolchain-gcc "lib")       ;libstdc++, libgcc_s
        curl
        openssl
        attr
        libssh
        bzip2
        libxml2
        acl
        libsodium
        (list util-linux "lib")           ;libuuid, libblkid, libmount
        xz))

(define-record-type* <guix-ld-configuration>
  guix-ld-configuration make-guix-ld-configuration
  guix-ld-configuration?
  ;; The guix-ld package.
  (guix-ld   guix-ld-configuration-guix-ld
             (default guix-ld))
  ;; The C library whose dynamic linker runs the programs.
  (glibc     guix-ld-configuration-glibc
             (default %toolchain-glibc))
  ;; A list of packages, or of (PACKAGE OUTPUT) lists, whose 'lib'
  ;; directories are where programs find libraries by default.
  (libraries guix-ld-configuration-libraries
             (default %guix-ld-default-libraries)))

(define %guix-ld-profile-directory
  ;; Where the system profile provides ld.so and the libraries.  This is also
  ;; what guix-ld falls back to when GUIX_LD or GUIX_LD_LIBRARY_PATH is unset.
  "/run/current-system/profile/share/guix-ld/lib")


;;;
;;; The library set.
;;;

(define (library-input library)
  "Return a gexp input for LIBRARY, a package or a (PACKAGE OUTPUT) list."
  (if (pair? library) (apply gexp-input library) library))

(define (guix-ld-libraries config)
  "Return a package whose share/guix-ld/lib directory is the union of the
'lib' directories of the libraries of CONFIG, plus 'ld.so', a link to the
dynamic linker of the glibc of CONFIG."
  (match-record config <guix-ld-configuration> (glibc libraries)
    (package
      (name "guix-ld-libraries")
      (version "0")
      (source #f)
      (build-system trivial-build-system)
      (arguments
       (list
        #:modules '((guix build union) (guix build utils))
        #:builder
        #~(begin
            (use-modules (guix build union) (guix build utils))

            (define lib
              (string-append #$output "/share/guix-ld/lib"))

            (mkdir-p (dirname lib))
            ;; create real directories, so that 'ld.so' can be added to lib 
            ;; even when there is a single library.
            (union-build lib
                         (filter file-exists?
                                 (map (lambda (prefix)
                                        (string-append prefix "/lib"))
                                      (list #$@(map library-input libraries))))
                         #:create-all-directories? #t)
            (let ((nss (string-append lib "/nss")))
              (when (file-exists? nss)
                (for-each (lambda (file)
                            (symlink file
                                     (string-append lib "/" (basename file))))
                          (find-files nss "\\.(so|chk)$"))))
            (symlink (string-append #$glibc #$%glibc-dynamic-linker)
                     (string-append lib "/ld.so")))))
      (home-page (package-home-page guix-ld))
      (synopsis "Libraries for programs that guix-ld runs")
      (description
       "This package provides the dynamic linker and the libraries that
programs built for other GNU/Linux distributions use by default when guix-ld
runs them.")
      (license (package-license guix-ld)))))


;;;
;;; The service.
;;;

(define (guix-ld-special-files config)
  (list (list %fhs-dynamic-linker
              (file-append (guix-ld-configuration-guix-ld config)
                           "/libexec/guix-ld"))))

(define %guix-ld-environment
  ;; Spell out the defaults of guix-ld, so that users can see them and add to
  ;; them, as in GUIX_LD_LIBRARY_PATH=$HOME/lib:$GUIX_LD_LIBRARY_PATH.
  `(("GUIX_LD" . ,(string-append %guix-ld-profile-directory "/ld.so"))
    ("GUIX_LD_LIBRARY_PATH" . ,%guix-ld-profile-directory)))

(define guix-ld-service-type
  (service-type
   (name 'guix-ld)
   (extensions
    (list (service-extension special-files-service-type
                             guix-ld-special-files)
          (service-extension profile-service-type
                             (compose list guix-ld-libraries))
          (service-extension session-environment-service-type
                             (const %guix-ld-environment))))
   ;; Other services can provide more libraries.
   (compose concatenate)
   (extend (lambda (config libraries)
             (guix-ld-configuration
              (inherit config)
              (libraries (append (guix-ld-configuration-libraries config)
                                 libraries)))))
   (default-value (guix-ld-configuration))
   (description
    "Install guix-ld where programs built for other GNU/Linux distributions
expect the dynamic linker, such as @file{/lib64/ld-linux-x86-64.so.2}, so that
they run unmodified, and provide them with a set of libraries.")))
