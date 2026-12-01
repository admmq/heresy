(use-modules (guix packages)
             (guix gexp)
             (guix build-system gnu)
             ((guix licenses) #:prefix license:)
             (gnu packages backup)
             (gnu packages bash)
             ((heresy lib) #:prefix heresy:))

(package
  (name "heresy-backuper")
  (version "1.0.0")
  (source (local-file "." name
                      #:recursive? #t
                      #:select? heresy:vcs-file?))
  (build-system gnu-build-system)
  (arguments
   (list
    #:make-flags #~(list (string-append "PREFIX=" #$output))
    #:phases
    #~(modify-phases %standard-phases
        (delete 'configure))))
  (native-inputs (list bats))
  (inputs (list libarchive))
  (home-page "")
  (synopsis "")
  (description "")
  (license #f))
