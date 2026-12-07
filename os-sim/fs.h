//
//  fs.h
//  os-sim
//
//  Basit dosya sistemi: sanal bir disk üzerinde dosya ve klasörler.
//
//  YAPI (gerçek Unix dosya sistemlerinin küçültülmüş hâli)
//  - Disk: 512 baytlık BLOKLAR dizisi. Dosya içerikleri bloklarda durur.
//  - Blok bitmap'i: hangi blok dolu, hangisi boş (1 = dolu).
//  - INODE: bir dosyanın "kimlik kartı": adı, boyutu, hangi bloklarda durduğu,
//    klasör mü dosya mı, hangi klasörün içinde olduğu.
//  - Kök klasör "/" her zaman 0 numaralı inode'dur.
//

#ifndef FS_H
#define FS_H

void fs_init(void);

void fs_ls(void);                                  // bulunulan klasörü listele
void fs_pwd(void);                                 // bulunulan klasörün tam yolu
void fs_mkdir(const char *name);                   // klasör oluştur
void fs_cd(const char *name);                      // klasör değiştir ("/", "..", ad)
void fs_touch(const char *name);                   // boş dosya oluştur
void fs_write(const char *name, const char *text); // dosyaya yaz (üzerine yazar)
void fs_append(const char *name, const char *text);// dosyanın sonuna ekle
void fs_cat(const char *name);                     // dosyayı oku
void fs_rm(const char *name);                      // dosya / boş klasör sil
void fs_df(void);                                  // disk kullanımı

#endif
