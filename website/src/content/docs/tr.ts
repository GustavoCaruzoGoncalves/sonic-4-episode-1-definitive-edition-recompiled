import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const tr: Docs = {
  title: "Belgeler", description: "Sonic 4 Episode I Recompiled nasıl kurulur, güncellenir ve oynanır: kontroller, çevrimiçi özellikler ve sık sorulan soruların yanıtları.",
  lead: "Oynamak için bilmeniz gerekenler. Daha derin teknik belgeler depoda.",
  guides: [
    { slug: "install", title: "Kurulum ve ilk çalıştırma", description: "Her platformda, indirmeden ilk bölüme kadar.", body: `
## Başlamadan önce

*Sonic the Hedgehog 4: Episode I* oyununun AB sürümünün (\`NPEB00153\`) size ait yasal kopyası gerekir: PSN \`.pkg\` dosyası ve onun \`.rap\` lisansı. Başka hiçbir sürüm çalışmaz.

[Sisteminizin paketini indirin](/download), sonra aşağıda ona ait bölümü izleyin.

## Windows

1. Kurulum programını çalıştırın. Yalnızca sizin kullanıcınız için kurar. Taşınabilir ZIP'i ise bir klasöre çıkarmanız yeterlidir.
2. Başlat menüsünden **Sonic 4 Recompiled** uygulamasını ya da klasördeki \`Sonic4RecompLauncher.exe\` dosyasını açın.
3. Windows bir DLL'nin eksik olduğunu söylerse [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) paketini kurun.

## Linux

- **AppImage:** \`chmod +x\` ile çalıştırılabilir yapın ve açın.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. Fedora'da bunu kullanın: sistemde olmayan SPIRV-Cross'u içerir.
- **Taşınabilir:** \`tar.gz\` dosyasını çıkarın ve \`Sonic4RecompLauncher\` programını çalıştırın.

## Android

APK'yı cihazda açın ve Android sorduğunda kuruluma izin verin. Yeni sürümler eskisinin üzerine kurulur.

## Nintendo Switch

Bu bir homebrew sürümüdür. Konsolunuzun homebrew çalıştırabiliyor olması gerekir; bu proje o kısmı anlatmaz.

1. ZIP içindeki \`switch\` klasörünü SD kartın kök dizinine kopyalayın.
2. \`.pkg\` ve \`.rap\` dosyalarınızı karttaki herhangi bir klasöre kopyalayın.
3. Homebrew Menu'ye tam bellekle girmek için yüklü herhangi bir oyunu açarken **R** düğmesini basılı tutun. Albüm yeterli belleği vermez.
4. **Sonic 4 Launcher** uygulamasını açın.

## Oyunu içe aktarma

1. Launcher'da PKG ve RAP içeren bir ZIP'i ya da iki dosyayı tek tek seçin.
2. İlk içe aktarmada çevrimiçi kalın. Launcher, paketi okumak için gereken RPCS3 projesinin herkese açık dosyalarını indirir. Sonraki içe aktarmalar bağlantı olmadan çalışır.
3. Bittiğinde **Oyna** düğmesine basın.

Windows, Linux ve Android'de launcher daha sonra cihazınızı ölçüp grafikleri seçebilir.

## Verileriniz nerede

| Sistem | Klasör |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | uygulamanın özel depolama alanı |
| Switch | \`/switch/Sonic4Recompiled/game\` |

Windows ve Linux'ta program kaldırılınca bu klasör kalır. Android'de uygulamayı kaldırmak verilerini siler.` },
    { slug: "update", title: "Güncelleme", description: "Kayıtlarınızı kaybetmeden launcher'dan ya da elle güncelleyin.", body: `
Launcher GitHub'da yeni sürümleri arar, kullandığınız biçimdeki paketi indirir ve kurmadan önce denetler. Ayarlar, kayıtlar ve içe aktarılan oyun pakete dahil değildir, bu yüzden yerinde kalır.

## Biçime göre

| Biçim | Ne olur |
|---|---|
| Windows kurulum programı | Launcher kapanır ve yeni kurulum programını başlatır. |
| Windows ZIP, Linux tar.gz | Dosyalar değiştirilir ve launcher yeniden açılır. |
| AppImage | Dosya değiştirilir. |
| .deb ve .rpm | Sisteminiz yetki ister. |
| Android | Android yeni APK'yı onaylamanızı ister. |
| Switch | Dosyalar değiştirilir. Launcher'ı yeniden açın. |

## 1.0.0 sürümünden geliyorsanız

1.0.0 sürümünün Windows ZIP'i, Linux tar.gz'si ve Switch sürümü kendini güncelleyemez. Bir kez elle yapın: yeni paketi çıkarın ya da yeni \`switch\` klasörünü eskisinin üzerine kopyalayın.

## Ön sürümler

Launcher yalnızca kararlı sürümleri sunar. Deneysel olanlar launcher'ın Ayarlar sayfasından açılabilir.

## RecompLauncher ile

Oyun RecompLauncher'dan başlatıldığında güncellemeler oradan gelir.` },
    { slug: "controls", title: "Kontroller ve hareketler", description: "Klavye, oyun kumandaları, dokunmatik, Drop Dash ve Peel Out.", body: `
## Hareketler

Adlar PlayStation 3 kumandasına aittir. Oyun, elinizdeki kumandanın simgelerini gösterir.

| Hareket | Komut |
|---|---|
| Zıplama | Çarpı veya Daire |
| Güdümlü saldırı | zıplayın, sonra yeniden Çarpı |
| Spin Dash | Aşağı'yı basılı tutup Çarpı'ya basın, sonra Aşağı'yı bırakın |
| Drop Dash | zıplayın, sonra Sonic yere inene kadar Kare'yi basılı tutun |
| Peel Out | Yukarı'yı basılı tutup Çarpı'ya basın, sonra Yukarı'yı bırakın |
| Super Sonic | havadayken Üçgen, yedi zümrüt ve 50 halka ile |

Xbox kumandasında Çarpı A, Kare X düğmesidir.

## Klavye

| Tuş | Düğme |
|---|---|
| Oklar | Yön tuşları |
| Z | Çarpı |
| X | Daire |
| A | Kare |
| S | Üçgen |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | hızlı menü |

## Drop Dash ve Peel Out

İkisi de varsayılan olarak açıktır ve hiçbiri özgün oyunda yoktu. Launcher'ın Oynanış sayfasındaki **Orijinal oyun** seçeneği ikisini de kapatır. Aynı seçenekler oyunda, Yardım ve Seçenekler altında, *Recomp Options* içinde de var. Drop Dash için Çarpı da kullanılabilir.

Bunlardan biri açıkken elde edilen sonuçlar çevrimiçi sıralamalara girmez.

## Hareket kontrolleri

Özel Bölüm'de özgün oyunun hareket kontrolleri var: labirenti döndürmek için eğin, zıplamak için hızla yukarı kaldırın. Varsayılan olarak kapalıdır. Oyunda Yardım ve Seçenekler, Ayarlar, *Özel Bölüm kontrolleri* yolundan açın.

Switch'te Joy-Con ve Pro Controller, Android'de telefonun kendi sensörleri veya bir kumanda, Windows ve Linux'ta sensörlü kumandalar kullanılır. Şimdiye kadar yalnızca Joy-Con'ları takılı bir Switch'te ve bir telefonda elle denendi.

## Hızlı menü

Oyun sırasında açılır, bölümü duraklatır; performans paneli ve launcher'a dönüş buradadır.

| Sistem | Nasıl açılır |
|---|---|
| Windows, Linux | Esc ya da Start ve Select birlikte |
| Android | Ekrandaki MENU, Geri ya da Start ve Select birlikte |
| Switch | + ve − birlikte ya da ekrandaki MENU |

## Ayarlar

Düğme atama, ölü bölge, hassasiyet ve titreşim launcher'dadır. Android ve Switch'te yeri ve boyutu düzenlenebilen dokunmatik düğmeler de var.` },
    { slug: "online", title: "Hesap ve çevrimiçi", description: "Hesap ne işe yarar, kim neyi görür ve sonuçlar nasıl sıralanır.", body: `
Hesap isteğe bağlıdır. Hesap veya bağlantı olmadan oyun her zamanki gibi çalışır. Sunucu bu projeye aittir. PSN değildir ve PSN hesaplarını kullanmaz.

## Size ne sağlar

- Tüm cihazlarınızda ilerlemeniz. İki kayıt farklıysa siz seçersiniz ve diğerinin bir kopyası saklanır.
- Başarımlarınız tek bir yerde.
- Oyunun kendi Sıralamalar menüsü.
- Launcher'da ve [bu sitede](/community) incelemeler ve yorumlar.
- Bu sitede, launcher'da ve oyunda arkadaşlar.

## Hesap oluşturma

[Buradan](/register) ya da launcher'dan oluşturun. İkisi aynı hesaptır. Sonra gönderdiğimiz kodla e-postanızı doğrulayın: arkadaşlık istekleri, incelemeler, yorumlar ve sıralamalı sonuçlar için gereklidir.

## Birden fazla oyuncu

Windows, Linux ve Android'de bir cihaz, her biri kendi kaydı ve başarımları olan birkaç hesap tutabilir. Switch'te konsolun her kullanıcısının kendininki vardır.

## Arkadaşlar

Bir oyuncu, isteğinizi kabul edince arkadaşınız olur. Tam kullanıcı adını bilmeniz gerekir. Arkadaşlar çevrimiçi olduğunuzu, hangi bölümde olduğunuzu, ne zamandır orada olduğunuzu ve en son ne zaman oynadığınızı görebilir. Her birini ya da hepsini [hesabınızda](/account#friends) kapatabilirsiniz.

## Sıralamalar

- Sonuçlar, oturumunuz açıkken oynadığınızda gönderilir. Çevrimdışı elde edilenler cihazda bekler.
- Drop Dash veya Peel Out açıkken elde edilen sonuçlar sıralamaya girmez.
- Her oyuncunun kendi cihazından geldikleri için tam olarak kanıtlanamazlar. Sıra dışı olanlar bir moderatörü bekler.

## Neler gönderilir

Profilinizde gördükleriniz, eşitleme açıksa kaydınız ve sonuçlarınız. Oyun dosyaları, lisanslar ve anahtarlar asla gönderilmez. Bkz. [gizlilik](/privacy).` },
    { slug: "troubleshooting", title: "Sorun giderme", description: "Bilinen sorunlar ve yapılabilecekler.", body: `
## İçe aktarma başarısız oluyor

- Dosyalar AB sürümünden, \`NPEB00153\`, olmalı ve \`.rap\` o \`.pkg\` dosyasına ait olmalıdır.
- İlk içe aktarma için internet bağlantısı gerekir.

## Windows bir DLL'nin eksik olduğunu söylüyor

[Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe) paketini kurun.

## Oyun Linux'ta başlamıyor

\`tar.gz\` klasöründeki \`check-deps.sh\` dosyasını çalıştırın. Neyin eksik olduğunu listeler. Fedora'da \`.rpm\` kullanın.

## Android'de siyah ekran

1.1.0 öncesi sürümler bazı telefonlarda siyah kalabilir; bu, yeni bir Adreno grafik yongasında görüldü. 1.1.0 sürümü bunu düzeltir.

## Oyun yavaş çalışıyor

- Launcher'da otomatik grafikleri yeniden çalıştırın ya da daha düşük bir çözünürlük seçin.
- Ucuz telefonlar 60 FPS'nin altında kalır. Oyunun hızı kare hızıyla değişmez.

## Switch sürümü kapanıyor ya da açılmıyor

Homebrew Menu'yü Albüm'den değil, bir oyunu başlatırken **R** düğmesini basılı tutarak açın. Yalnızca ilk model (V1) denendi.

## "Güncelleme başarısız"

1.0.0 sürümünün Windows ZIP'i, Linux tar.gz'si ve Switch sürümü [bir kez elle güncelleme](/docs/update) ister.

## Android yeni sürümü reddediyor

Yeni APK'nın imzası yüklü olanla aynı olmalıdır. Yalnızca [bu projenin sürümlerindeki](/download) dosyaları kullanın.

## Hâlâ çözülmedi mi?

Cihazınızı, sürümünüzü ve ne yaptığınızı yazarak [bir sorun bildirin](${REPO_URL}/issues). Lütfen oyun dosyası veya anahtar eklemeyin. [Discord](${DISCORD_URL}) üzerinden de sorabilirsiniz.` },
    { slug: "faq", title: "Sık sorulan sorular", description: "Oyun, dosyalar ve proje hakkında kısa yanıtlar.", body: `
## Bu bir emülatör mü?

Hayır. Oyunun kodu önceden C ve C++ diline çevrildi ve her sistem için derlendi. Siz oynarken hiçbir şey çevrilmez.

## Oyun içinde mi?

Hayır. Kendi yasal kopyanız gerekir: AB sürümünün \`.pkg\` ve \`.rap\` dosyaları.

## Ücretsiz mi?

Evet. Projenin kodu MIT lisansıyla açıktır.

## Resmî mi?

Hayır. Bu bir hayran projesidir; SEGA, Sonic Team veya Sony ile bağlantısı yoktur.

## Hangi diller var?

Launcher'da ve oyunda on altı dil. Özgün oyunda olmayan çeviriler, ana dili konuşurları tarafından gözden geçirilmedi.

## Hesaba ihtiyacım var mı?

Hayır. Yalnızca eşitleme, sıralamalar, arkadaşlar ve topluluk içindir.

## Güncelleyince kaydım silinir mi?

Hayır. Kayıtlar ve ayarlar programdan ayrı tutulur.

## iPhone veya Mac'te çalışır mı?

Hayır. Windows, Linux, Android ve Nintendo Switch sürümleri var.

## 32 bit Android telefonlar için bir sürüm var mı?

Hayır. 64 bit ARM işlemci, Android 10 ve Vulkan gerekir.

## Yardım edebilir miyim?

Evet. [Pull request'ler ve sorun bildirimleri](${REPO_URL}) memnuniyetle karşılanır, çevirilerin gözden geçirilmesi de.` },
    { slug: "technical", title: "Teknik belgeler", description: "Runtime'lar, çizici, derleme ve sunucu hakkında nerede okunur.", body: `
Bu belgeler depoda, İngilizce olarak bulunur.

## Oyun

- [Nasıl derlenir](${doc("BUILDING.md")})
- [Neler denendi, neler denenmedi](${doc("DEVELOPMENT_STATUS.md")})
- [Kare zamanlaması](${doc("docs/FRAME_TIMING.md")}): oyun hızının kare hızından nasıl ayrıldığı
- [Bütün bir bölüm boyunca 60 FPS](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): oyun içindeki ayarlar ekranı
- [İçe aktarmanın gerektirdiği dosyalar](${doc("docs/KEYS.md")}) ve nedeni
- [Üçüncü taraf bildirimleri](${doc("THIRD_PARTY_NOTICES.md")})

## Diğerleri

- [Çevrimiçi sunucu](${SERVER_REPO_URL}), Rust ile yazıldı
- [ps3recomp](${PS3RECOMP_URL}), runtime'ın doğduğu araç seti` },
  ],
  legal: { title: "Yasal bildirim", description: "Sonic 4 Episode I Recompiled bağımsız bir hayran projesidir. Sahiplik, lisanslar ve iletişim.", body: `
## Bağımsız bir proje

Sonic 4 Episode I Recompiled bir hayran tarafından yapılıyor. SEGA, Sonic Team, Sony Interactive Entertainment veya Nintendo ile bağlantılı değildir; onlar tarafından yetkilendirilmemiş, desteklenmemiş ya da onaylanmamıştır.

## Adlar ve görseller

*Sonic the Hedgehog* ve *SEGA*, SEGA Corporation'ın ticari markalarıdır. *PlayStation* ve *PS3*, Sony Interactive Entertainment'ın ticari markalarıdır. *Nintendo Switch*, Nintendo'nun ticari markasıdır. Diğer adlar sahiplerine aittir.

Oyun, karakterleri, müziği ve görselleri SEGA'ya aittir. Bu sitedeki videolar ve resimler projeden kaydedildi ve yalnızca onu tanıtmak için gösteriliyor.

## Neler dağıtılıyor

Paketler oyun dosyası, lisans veya PlayStation 3 anahtarı içermez. Oynamak için herkes kendi yasal kopyasını kullanır.

## Lisanslar

Proje için yazılan kod [MIT lisansı](${doc("LICENSE")}) altındadır. Diğer bileşenler [kendi lisanslarını](${doc("THIRD_PARTY_NOTICES.md")}) korur. Bu sitenin yazı tipleri olan Kanit, Exo 2 ve Inter, SIL Open Font License altındadır.

## Platform simgeleri

Linux maskotu Tux'u Larry Ewing (lewing@isc.tamu.edu), The GIMP ile yarattı. Android robotu, Google tarafından oluşturulan ve paylaşılan çalışmadan çoğaltılmıştır ve [Creative Commons 3.0 Atıf Lisansı](https://creativecommons.org/licenses/by/3.0/) koşullarına göre kullanılmaktadır. Windows ve Nintendo Switch simgeleri bu site için çizildi ve o markaların logoları değildir.

## Hak sahipleri

Buradaki bir şey haklarınızı ilgilendiriyorsa [bir bildirim açın](${REPO_URL}/issues).` },
  privacy: { title: "Gizlilik", description: "Bu sitenin ve çevrimiçi sunucunun hakkınızda ne tuttuğu, ne kadar tuttuğu ve nasıl silineceği.", body: `
## Siteyi ziyaret

Reklam, analiz veya üçüncü taraf betiği yok. Sürüm listesi GitHub'dan gelir, ama onu tarayıcınız değil, bu sitenin sunucusu ister. İndirmeler doğrudan GitHub'a gider.

## Çerezler

Menüden dil seçmek bu seçimi kaydeder. Oturum açmak dört tane daha ekler; hepsi oturum için gereklidir. O zamana kadar hiç çerez yoktur.

| Çerez | Nedir |
|---|---|
| \`s4_lang\` | seçtiğiniz dil, bir yıl boyunca |
| \`s4_access\` | oturumunuz, 15 dakika boyunca |
| \`s4_refresh\` | oturumu yeniler, 60 güne kadar |
| \`s4_device\` | bu tarayıcı için rastgele bir sayı; yeniden oturum açınca başka cihaz eklenmez |
| \`s4_signed_in\` | sayfaya bir oturum olduğunu bildirir |

Betikler yalnızca sonuncusunu okuyabilir. Çıkış yapmak oturumu siler, dili veya cihaz numarasını silmez.

## Hesabınız

Hesap, projenin çevrimiçi sunucusuna aittir ve launcher ile oyunun kullandığı hesabın aynısıdır. Bu sitenin kendi veritabanı yoktur.

| Tutulan | Ne kadar süreyle |
|---|---|
| Kullanıcı adı, e-posta, parolanın korunmuş hâli (Argon2id) | hesabı silene kadar |
| Bağlı cihazlar | kaldırılana kadar |
| Oturum açmalar, IP adresi olmadan | 90 gün |
| Eşitlenen kayıtlar | son 50 tanesi, siz silene kadar |
| Başarımlar, sonuçlar, incelemeler | siz onları ya da hesabı silene kadar |
| Şu anda ne oynadığınız | yalnızca o an, geçmiş tutulmaz |
| Launcher'dan gönderilen sorun raporları | 180 gün |

E-postanız diğer oyunculara asla gösterilmez. Arkadaşların ve diğer oyuncuların ne göreceği [hesabınızda](/account#settings) seçilir.

## Her şeyi silme

[Hesabım, Ayarlar](/account#settings) bölümündeki *Hesabımı sil* hesabı ve ona ait olanları siler. Başkalarının yorumlarınızın altına yazdığı yanıtlar, adınız ve metniniz olmadan kalır. Moderasyon ve hesap olaylarının kayıtları tutulur. Cihazlarınızdaki kayıtlara dokunulmaz.` },
};
export default tr;
