(define-module (heresy pkgs guix-ld)
  #:use-module ((gnu packages bootstrap) #:select (glibc-dynamic-linker))
  #:use-module (guix build-system gnu)
  #:use-module (guix gexp)
  #:use-module (guix git-download)
  #:use-module ((guix licenses) #:prefix license:)
  #:use-module (guix packages)
  #:use-module (guix search-paths)
  #:use-module (guix utils)
  #:export (guix-ld
            %guix-ld-supported-systems))

(define %guix-ld-supported-systems
  ;; The systems guix-ld has been ported to; see src/arch.S.
  '("x86_64-linux" "i686-linux" "aarch64-linux" "riscv64-linux"))

(define guix-ld
  (package
    (name "guix-ld")
    (version "0.1.0")
    (source (origin
              (method git-fetch)
              (uri (git-reference
                    (url "https://github.com/admmq/guix-ld")
                    (commit "5be16d58f49dc96c7677f4f60a876d8645ae94e9")))
              (file-name (git-file-name name version))
              (sha256
               (base32
                "1ka9zcjd0582dfy32q9zyq31rm25hsd977y428dgjxxp12q0nhw1"))))
    (build-system gnu-build-system)
    (arguments
     (list
      #:make-flags
      #~(list (string-append "CC=" #$(cc-for-target))
              (string-append "prefix=" #$output))
      #:phases
      #~(modify-phases %standard-phases
          (delete 'configure)
          (add-after 'strip 'installcheck
            ;; Test the installed guix-ld as well, since it has been
            ;; stripped.
            (lambda* (#:key tests? make-flags #:allow-other-keys)
              (when tests?
                (apply invoke "make" "installcheck" make-flags)))))))
    (native-search-paths
     ;; In a profile, such as that of 'guix shell guix-ld glibc zlib', make
     ;; the libraries of the profile, and its ld.so if it has one, those of
     ;; the programs that guix-ld runs.
     (list (search-path-specification
            (variable "GUIX_LD_LIBRARY_PATH")
            (files '("lib")))
           (search-path-specification
            (variable "GUIX_LD")
            (file-type 'regular)
            (separator #f)
            (files (map (lambda (system)
                          (string-drop (glibc-dynamic-linker system) 1))
                        %guix-ld-supported-systems)))))
    (supported-systems %guix-ld-supported-systems)
    ;; FIXME: Replace with the URL of the published repository.
    (home-page "https://example.org/guix-ld")
    (synopsis "Run unpatched dynamic binaries on Guix System")
    (description
     "guix-ld is a shim dynamic linker for programs built for other GNU/Linux
distributions, which expect the dynamic linker (@file{ld.so}) at a standard
location such as @file{/lib64/ld-linux-x86-64.so.2}.  Installed there, it
loads the dynamic linker named by @env{GUIX_LD} and lets programs find the
libraries in @env{GUIX_LD_LIBRARY_PATH}, without changing the environment of
the programs and their child processes.  The @command{guix-ld} command runs a
program the same way.")
    (license license:gpl3+)))
