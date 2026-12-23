(use-modules (gnu) (gnu system nss)
             (gnu system privilege)
             (gnu services shepherd)
             (gnu services mcron)
             (gnu packages java)
             (gnu packages cryptsetup)
             ((gnu packages base) #:select (glibc))
             ((heresy srvcs system) #:prefix heresy:)
             ((heresy srvcs guix-ld) #:prefix heresy:)
             ((heresy pkgs utils) #:prefix heresy:))
(use-service-modules ssh networking avahi dbus)
(use-package-modules linux bootloaders certs window-management
                     gnome emacs emacs-xyz games password-utils
                     fontutils nfs libusb gl glib pulseaudio sdl vulkan xdisorg
                     xorg nss gtk cups xml)

(operating-system
 (initrd-modules (append (list "hv_storvsc" "hv_vmbus" "hv_utils"
                               "hid-hyperv" "hv_balloon" "hyperv_drm")
                         %base-initrd-modules))
 (host-name "devbox")
 (timezone "Europe/Moscow")
 (locale "en_US.utf8")

 (bootloader (bootloader-configuration
              (bootloader grub-efi-bootloader)
              (targets '("/boot/efi"))))

 (mapped-devices
  (list (mapped-device
          (source (uuid "ce17529d-4c51-4f38-9064-48d0261f4746"))
          (target "cryptroot")
          (type luks-device-mapping))))

 (swap-devices (list (swap-space
                       (target "/swapfile"))))

 (file-systems (append
                (list (file-system
                        (device (file-system-label "ROOT"))
                        (mount-point "/")
                        (type "ext4")
                        (dependencies mapped-devices))
                      (file-system
                       (device (file-system-label "BOOT"))
                       (mount-point "/boot/efi")
                       (type "vfat")))
                %base-file-systems))

 (users (cons (user-account
               (name "user")
               (comment "λ")
               (group "users")
               (supplementary-groups '("wheel" "netdev")))
              %base-user-accounts))

 (packages (append
            (list cryptsetup
                  glibc
                  heresy:heresy-backuper)
            %base-packages))

 (services (append
            (list (service openssh-service-type)
                  ;; Add udev rules for MTP devices so that non-root users can access
                  ;; them.
                  (simple-service 'mtp udev-service-type (list libmtp))

                  (service heresy:guix-ld-service-type
                           (heresy:guix-ld-configuration
                            (libraries
                             (cons*
                              alsa-lib dbus fontconfig freetype glib mesa pulseaudio
                              libx11 libxcb libxcomposite libxcursor libxdamage libxext
                              libxfixes libxi libxkbcommon libxkbfile libxrandr
                              libxrender libxtst
                              at-spi2-core cairo cups eudev expat gtk+ pango
                              libsecret nspr (list nss "out")
                              heresy:%guix-ld-default-libraries))))

                  ;; VS Code Server looks for libstdc++ here.
                  (extra-special-file "/usr/lib64/libstdc++.so.6"
                                      (string-append heresy:%guix-ld-profile-directory
                                                     "/libstdc++.so.6"))

                  ;; Allow desktop users to also mount NTFS and NFS file systems
                  ;; without root.
                  (simple-service 'mount-setuid-helpers privileged-program-service-type
                                  (map file-like->setuid-program
                                       (list (file-append nfs-utils "/sbin/mount.nfs")
                                             (file-append ntfs-3g "/sbin/mount.ntfs-3g"))))

                  (service static-networking-service-type
                           (list (static-networking
                                  (addresses
                                   (list (network-address
                                          (device "eth0")
                                          (value "192.168.1.253/24"))))
                                  (routes
                                   (list (network-route
                                          (destination "default")
                                          (gateway "192.168.1.1"))))
                                  (name-servers '("8.8.8.8")))))

                  ;; The D-Bus clique.
                  (service avahi-service-type)
                  (service polkit-service-type)
                  (service dbus-root-service-type)
                  (service ntp-service-type))
            heresy:%base-services))

 (name-service-switch %mdns-host-lookup-nss))
