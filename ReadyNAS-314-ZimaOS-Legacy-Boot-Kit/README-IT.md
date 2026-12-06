# ReadyNAS 314 – Kit di avvio Legacy BIOS per ZimaOS

**Anteprima 0.1.0 · Riferimento collaudato: ZimaOS 1.8.1 / Linux 6.18.9**

Progetto indipendente e non ufficiale per Netgear ReadyNAS RN314: [progetto principale](https://github.com/scozzaro/readynas-314-with-zimaos). [English](README.md).

**Stato:** la configurazione originale personalizzata è stata collaudata su un RN314 reale. Il kernel presente sulla USB interna e quelli estratti dagli slot A e B della USB ZimaOS sono identici (SHA-256). Il generatore ha inoltre riprodotto esattamente il file Syslinux modificato di 670 byte da quello originale di 522 byte, con entrambi i checksum corrispondenti; i file privati non sono inclusi. La nuova automazione ha superato test unitari, inclusa una simulazione di installazione e ripristino su file temporanei; **non è ancora collaudata su dispositivi fisici**. Non avviare installazione o ripristino sul NAS di produzione. Verificare su supporti di prova.

## 1. Principio di funzionamento

    BIOS Legacy → USB interna FAT originale / Syslinux
                → bzImage aggiunto, estratto dallo slot A ZimaOS
                → root=PARTUUID=<PARTUUID sistema A esterno> rauc.slot=A
                → sistema operativo sulla USB esterna

La modifica riguarda soltanto due file: il nuovo `bzImage` e il file `SYSLINUX.CFG` aggiornato. Kernel Netgear, initramfs, archivio root, bootloader originale e voci di avvio preesistenti restano invariati. Il kit non distribuisce firmware, kernel binari, immagini private, configurazioni originali Netgear o identificativi del NAS.

La normale procedura di ZimaOS prevede UEFI ([progetto ufficiale](https://github.com/IceWhaleTech/ZimaOS)); questa soluzione Legacy è un adattamento non ufficiale.

## 2. Prerequisiti e precauzioni

- RN314 con USB interna originale funzionante, non modificata, di circa 250 MB (il supporto collaudato è di 250.609.664 byte). Layout differenti non sono supportati da questa anteprima.
- USB esterna con **ZimaOS 1.8.1 già installato**, da non confondere con la chiavetta di installazione. Prepararla su un computer UEFI o macchina virtuale compatibile, seguendo le istruzioni ufficiali. Il dispositivo selezionato dall'installer sarà cancellato: mai rendergli accessibili i dischi dati.
- Backup completo **a freddo** della USB interna, verificato con dimensione e SHA-256, oltre ai backup della USB esterna e dei dati, su un supporto indipendente. Conservare il tutto privatamente. Il backup dei singoli file non sostituisce un'immagine integrale.
- Ambiente Linux di manutenzione indipendente dal NAS di produzione, con Python 3.8+, util-linux (`lsblk`, `blkid`, `findmnt`) e `unsquashfs` con supporto LZO (su Debian: pacchetto `squashfs-tools`). Su Mac si può preparare il pacchetto offline con Python 3 e `brew install squashfs` ([formula Homebrew](https://formulae.brew.sh/formula/squashfs)). La disponibilità dipende dalla versione macOS.
- L'automazione della scrittura è ammessa solo sotto Linux e rifiuta l'ambiente ZimaOS in esecuzione. Non è garantito che ogni RN314 avvii un sistema Linux di soccorso: prima di procedere occorre un metodo indipendente, fisicamente disponibile e verificato di manutenzione e ripristino. In mancanza, fermarsi.
- Scollegare fisicamente i dischi dati durante installazioni e prove di avvio; non eseguire `mkfs`, `mdadm --create`, `wipefs`, né selezionare i dischi dati nell'installer. Le modalità FactoryDefault e OSReinstall originali potrebbero alterare i dischi: non eseguirle sui dati di produzione.
- Il kit si occupa solo del boot. Non importa RAID1, non installa il driver LCD, non configura Docker.

## 3. Identificazione e backup

In Linux di manutenzione, identificare i dispositivi:

    lsblk -o NAME,PATH,SIZE,TYPE,TRAN,MODEL,SERIAL,FSTYPE,PARTLABEL,PARTUUID,MOUNTPOINTS
    ls -l /dev/disk/by-id/

Non assumere mai che `sdc` o `sdd` siano corretti: verificare seriale, tipo, dimensione e filesystem. A USB interna smontata, eseguire prima il backup dell'intero dispositivo con uno strumento di imaging affidabile, su un supporto fisicamente diverso; verificare dimensione e checksum e il metodo di recupero. Montare poi in sola lettura la sua partizione FAT identificata, ad esempio in `/mnt/rn314-internal` (creare prima la directory). La radice FAT deve contenere `SYSLINUX.CFG`, `KERNEL`, `INITRD.GZ`, `ROOT.TLZ`, `ldlinux.sys`.

Lavorare nella directory del kit, su un supporto di manutenzione separato. Inserire nei percorsi i propri identificativi effettivi prima di eseguire:

    M=/mnt/rn314-internal
    EXT=/dev/disk/by-id/<disco-USB-ZimaOS-installato-verificato>
    sudo python3 bootkit.py backup --mount "$M" --output "$PWD/original-backup"

Il comando copia il file Syslinux originale, eventuale `bzImage` già presente e verifica le copie. Salva gli hash dei quattro file Netgear e l'identità della USB; non scrive nella USB interna. Il backup deve restare privato. La directory di destinazione non deve esistere.

## 4. Preparazione offline

Su Linux, metodo raccomandato (ricerca lo slot A sul disco esplicitamente selezionato):

    sudo python3 bootkit.py prepare-linux \
      --external-disk "$EXT" \
      --original-config "$PWD/original-backup/SYSLINUX.CFG" \
      --output "$PWD/prepared"

Su Mac/Linux, se già si possiede una copia della partizione `casaos-kernel0` e si conosce il PARTUUID GPT di `casaos-system0` dello stesso disco:

    python3 bootkit.py prepare \
      --kernel-image /percorso/kernel-A.img \
      --root-partuuid <PARTUUID-GPT-effettivo-di-system0> \
      --original-config /percorso/SYSLINUX.CFG \
      --output "$PWD/prepared"

Sostituire tutti i segnaposto. Non utilizzare UUID del filesystem o PARTUUID della partizione kernel. Il file originale viene conservato byte per byte; il file generato usa terminatori LF, imposta timeout 10 secondi, prompt abilitato, default ZimaOS e aggiunge la nuova voce di avvio senza eliminare le voci precedenti.

Il file `bzImage` è estratto dal filesystem SquashFS LZO: non va letto dai primi byte della partizione. Hash SHA-256 verificato nel collaudo:

    ec254c28067d829da827ac54be223b47534d6b2ac72ad1dea397706830e8eb90

Dimensione: 15.159.488 byte. Un hash diverso può essere quello di un'altra versione valida, ma questa anteprima **consente la scrittura solo per il kernel di riferimento**. È comunque essenziale verificare che lo slot di sistema abbinato appartenga all'installazione di ZimaOS 1.8.1 collaudata: il solo hash del kernel non garantisce tale compatibilità.

    python3 bootkit.py verify --bundle "$PWD/prepared"

Se la preparazione su Linux è stata effettuata con sudo, usare sudo anche per la verifica, perché la directory generata è privata.

Il controllo del manifest e degli hash rileva modifiche o errori, non certifica l'autenticità. Utilizzare esclusivamente immagini ufficiali.

## 5. Verifica prima dell'installazione

Sempre da Linux di manutenzione:

    sudo python3 bootkit.py install --bundle "$PWD/prepared" \
      --mount "$M" --external-disk "$EXT" --backup "$PWD/original-backup"

Senza `--apply`, il comando è di sola verifica: controlla mount FAT esatto, seriale/dimensioni, configurazione originale, hash dei file Netgear, assenza di un `bzImage` preesistente, spazio disponibile, corrispondenza del kernel e PARTUUID dello slot A esterno.

Soltanto dopo backup indipendente, prova su supporti sacrificabili e verifica positiva: montare in lettura/scrittura la partizione FAT corretta; aggiungere `--apply` allo stesso comando e digitare `INSTALL RN314 BOOT PATCH` solo se i dispositivi visualizzati sono quelli attesi. Il kernel viene scritto e sincronizzato prima di sostituire il file di configurazione. Il rename su FAT non garantisce protezione da interruzioni elettriche.

    sudo python3 bootkit.py verify --bundle "$PWD/prepared" --mount "$M"

Smontare correttamente i dispositivi prima di riavviare. Provare inizialmente con i dischi dati scollegati:

    cat /proc/cmdline
    uname -r
    rauc status

Controllare PARTUUID, `rauc.slot=A`, Linux 6.18.9 e slot A. La verifica dei file non equivale a una prova di avvio fisico.

## 6. Ripristino

Da Linux di manutenzione, con il backup originale verificato:

    sudo python3 bootkit.py restore --bundle "$PWD/prepared" \
      --mount "$M" --backup "$PWD/original-backup"

È una sola verifica. Per eseguire il ripristino aggiungere `--apply` e digitare `RESTORE RN314 BOOT CONFIG`. Lo strumento ripristina prima la configurazione originale e poi rimuove esclusivamente il kernel aggiunto che corrisponde al checksum atteso, se presente. Si ferma in presenza di modifiche inattese o backup riferiti ad altri dispositivi. Se si verifica un errore, rimane un file di staging `.RN314-TEMP`, oppure il dispositivo non è accessibile, utilizzare la procedura di recupero a freddo verificata prima dell'installazione. Non sostituire la propria USB interna con l'immagine di un altro NAS.

## 7. Aggiornamenti RAUC

L'avvio personalizzato punta allo slot A e bypassa la selezione automatica A/B di GRUB/RAUC. Il kernel nella USB interna non viene aggiornato automaticamente. Non effettuare aggiornamenti alla cieca: nuova coppia kernel/rootfs, driver LCD e protezioni RAID/applicazioni devono essere verificati in un ambiente separato. L'anteprima non sovrascrive una patch già installata e non implementa aggiornamenti o failover automatici.

## 8. Test e pubblicazione

`python3 -m unittest discover -s tests -v` esegue test su file sintetici, con dispositivi simulati. Consultare `TESTS.txt` e `PUBLICATION.md` prima di pubblicare. Nessuna immagine USB o binario è incluso. Non pubblicare directory `prepared`, backup, manifest reali, configurazioni private o immagini.

Crediti: Vincenzo Scozzaro (Italia), per migrazione e collaudo fisico del progetto RN314. Ringraziamenti al team ZimaOS/IceWhale Technology e agli autori del software originale.
