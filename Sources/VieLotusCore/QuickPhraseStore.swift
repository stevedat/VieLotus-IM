// SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial
// Copyright (c) 2026 Trần Phát Đạt (Steve Dat)
#if !os(Android)
import Foundation

/// Soft pastel color tags for quick phrases so users can visually locate categories
/// at a glance while panning the 2D Fisheye Honeycomb Cloud without harsh or glaring colors.
public enum QuickPhraseColorTag: String, Codable, CaseIterable, Sendable, Identifiable {
    case none       // Mặc định (Không gắn màu)
    case peach      // Hồng đào dịu
    case sage       // Xanh bạc hà dịu
    case sky        // Xanh mây dịu
    case lavender   // Tím oải hương dịu
    case sand       // Vàng kem ấm
    case rose       // Hồng phấn sen

    public var id: String { rawValue }

    public var displayName: String {
        switch self {
        case .peach: return "Cam đào Pastel"
        case .sage: return "Xanh bạc hà Pastel"
        case .sky: return "Xanh mây Pastel"
        case .lavender: return "Tím oải hương Pastel"
        case .sand: return "Vàng kem Pastel"
        case .rose: return "Hồng phấn Pastel"
        case .none: return "Mặc định (Không màu)"
        }
    }

    public func localizedDisplayName(isEnglish: Bool) -> String {
        guard isEnglish else { return displayName }
        switch self {
        case .peach: return "Peach Pastel"
        case .sage: return "Sage Mint Pastel"
        case .sky: return "Sky Blue Pastel"
        case .lavender: return "Lavender Pastel"
        case .sand: return "Warm Sand Pastel"
        case .rose: return "Lotus Rose Pastel"
        case .none: return "Default (No color)"
        }
    }

    /// Soft pastel RGB components `(r, g, b)` for the indicator dot and color swatch.
    public func dotRGB(isDark: Bool) -> (r: Double, g: Double, b: Double)? {
        switch self {
        case .peach:
            return isDark ? (0.88, 0.67, 0.55) : (0.86, 0.58, 0.44)
        case .sage:
            return isDark ? (0.58, 0.80, 0.67) : (0.44, 0.71, 0.55)
        case .sky:
            return isDark ? (0.58, 0.75, 0.90) : (0.44, 0.65, 0.85)
        case .lavender:
            return isDark ? (0.73, 0.65, 0.89) : (0.62, 0.53, 0.82)
        case .sand:
            return isDark ? (0.85, 0.77, 0.53) : (0.79, 0.68, 0.41)
        case .rose:
            return isDark ? (0.87, 0.63, 0.72) : (0.82, 0.53, 0.64)
        case .none:
            return nil
        }
    }

    /// Soft pastel surface fill RGB `(r, g, b)` for the pill background (low-saturation, eye-friendly).
    public func surfaceRGB(isDark: Bool) -> (r: Double, g: Double, b: Double)? {
        switch self {
        case .peach:
            return isDark ? (0.31, 0.25, 0.23) : (0.99, 0.94, 0.90)
        case .sage:
            return isDark ? (0.22, 0.29, 0.26) : (0.91, 0.97, 0.93)
        case .sky:
            return isDark ? (0.22, 0.27, 0.33) : (0.91, 0.95, 0.99)
        case .lavender:
            return isDark ? (0.27, 0.24, 0.33) : (0.95, 0.93, 0.99)
        case .sand:
            return isDark ? (0.30, 0.28, 0.22) : (0.98, 0.96, 0.89)
        case .rose:
            return isDark ? (0.31, 0.23, 0.27) : (0.99, 0.92, 0.95)
        case .none:
            return nil
        }
    }
}

/// Typing language namespace for Quick Phrases so Vietnamese, English, Spanish, Portuguese, French, and German modes
/// each maintain their own defaults, user customizations, and pastel color tags.
public enum QuickPhraseLanguage: String, Codable, CaseIterable, Sendable, Identifiable {
    case vietnamese = "vi"
    case english = "en"
    case spanish = "es"
    case portuguese = "pt"
    case french = "fr"
    case german = "de"
    case indonesian = "id"
    case italian = "it"

    public var id: String { rawValue }

    public var shortBadge: String {
        switch self {
        case .vietnamese: return "VI"
        case .english: return "EN"
        case .spanish: return "ES"
        case .portuguese: return "PT"
        case .french: return "FR"
        case .german: return "DE"
        case .indonesian: return "ID"
        case .italian: return "IT"
        }
    }

    public var displayName: String {
        switch self {
        case .vietnamese: return "Tiếng Việt"
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Bahasa Indonesia"
        case .italian: return "Italiano"
        }
    }

    public func localizedDisplayName(isEnglishUI: Bool) -> String {
        switch self {
        case .vietnamese: return isEnglishUI ? "Vietnamese" : "Tiếng Việt"
        case .english: return "English"
        case .spanish: return "Español"
        case .portuguese: return "Português"
        case .french: return "Français"
        case .german: return "Deutsch"
        case .indonesian: return "Bahasa Indonesia"
        case .italian: return "Italiano"
        }
    }
}

/// Represents a single ready-made quick phrase (mẫu câu sẵn) in the keyboard's `≡` menu.
public struct QuickPhraseItem: Codable, Equatable, Sendable, Identifiable {
    public let id: String
    public var phrase: String
    public var colorTag: QuickPhraseColorTag

    public init(id: String, phrase: String, colorTag: QuickPhraseColorTag = .none) {
        self.id = id
        self.phrase = phrase
        self.colorTag = colorTag
    }

    /// Resolves the text to insert when tapped on the keyboard.
    public func resolvedText() -> String {
        phrase
    }
}

/// Manages the built-in and user-customized Quick Phrases (Mẫu câu sẵn) shared between
/// the host app and the keyboard extension via App Group UserDefaults.
public final class QuickPhraseStore: @unchecked Sendable {
    public static let shared = QuickPhraseStore()
    public static let quickPhrasesDidChangeNotification = Notification.Name("org.vielotus.inputmethod.quickPhrasesDidChange")

    private let storageKey = "QuickPhrasesV2"
    private let tagStorageKey = "QuickPhraseTagsV1"
    private let englishStorageKey = "QuickPhrasesEN_V1"
    private let englishTagStorageKey = "QuickPhraseTagsEN_V1"
    private let spanishStorageKey = "QuickPhrasesES_V1"
    private let spanishTagStorageKey = "QuickPhraseTagsES_V1"
    private let portugueseStorageKey = "QuickPhrasesPT_V1"
    private let portugueseTagStorageKey = "QuickPhraseTagsPT_V1"
    private let frenchStorageKey = "QuickPhrasesFR_V1"
    private let frenchTagStorageKey = "QuickPhraseTagsFR_V1"
    private let germanStorageKey = "QuickPhrasesDE_V1"
    private let germanTagStorageKey = "QuickPhraseTagsDE_V1"
    private let indonesianStorageKey = "QuickPhrasesID_V1"
    private let indonesianTagStorageKey = "QuickPhraseTagsID_V1"
    private let italianStorageKey = "QuickPhrasesIT_V1"
    private let italianTagStorageKey = "QuickPhraseTagsIT_V1"
    private let defaults: UserDefaults

    public static let defaultRows: [[QuickPhraseItem]] = [
        // Hàng 1: Chào hỏi & Cảm ơn
        [
            QuickPhraseItem(id: "r1_0", phrase: "Chúc bạn ngày mới tốt lành!"),
            QuickPhraseItem(id: "r1_1", phrase: "Xin chào bạn!"),
            QuickPhraseItem(id: "r1_2", phrase: "Cảm ơn bạn nhiều nhé!"),
            QuickPhraseItem(id: "r1_3", phrase: "Xin lỗi, mình phản hồi trễ nhé."),
            QuickPhraseItem(id: "r1_4", phrase: "Rất vui được hợp tác cùng bạn.")
        ],
        // Hàng 2: Di chuyển & Thời gian
        [
            QuickPhraseItem(id: "r2_0", phrase: "Mình sắp tới nơi rồi nhé."),
            QuickPhraseItem(id: "r2_1", phrase: "Đợi mình một chút nhé."),
            QuickPhraseItem(id: "r2_2", phrase: "Mình đang trên đường tới nhé."),
            QuickPhraseItem(id: "r2_3", phrase: "Mình đang bận, lát gọi lại nhé."),
            QuickPhraseItem(id: "r2_4", phrase: "Gọi lại cho mình khi rảnh nhé.")
        ],
        // Hàng 3: Công việc & Xác nhận
        [
            QuickPhraseItem(id: "r3_0", phrase: "Để mình kiểm tra lại nhé."),
            QuickPhraseItem(id: "r3_1", phrase: "Đồng ý, cứ làm như vậy nhé!"),
            QuickPhraseItem(id: "r3_2", phrase: "Mình đã hoàn thành xong rồi nhé."),
            QuickPhraseItem(id: "r3_3", phrase: "Gửi vị trí cho mình nhé."),
            QuickPhraseItem(id: "r3_4", phrase: "Mình đã về đến nhà an toàn rồi.")
        ],
        // Hàng 4: Hẹn gặp & Nhờ hỗ trợ
        [
            QuickPhraseItem(id: "r4_0", phrase: "Trưa nay đi ăn cùng mình không?"),
            QuickPhraseItem(id: "r4_1", phrase: "Bạn đang ở đâu thế?"),
            QuickPhraseItem(id: "r4_2", phrase: "Khi nào rảnh đi cà phê nhé!"),
            QuickPhraseItem(id: "r4_3", phrase: "Nhờ bạn giúp mình việc này với ạ."),
            QuickPhraseItem(id: "r4_4", phrase: "Chúc bạn buổi tối vui vẻ nhé!")
        ]
    ]

    public static let defaultEnglishRows: [[QuickPhraseItem]] = [
        // Row 1: Greetings & Thanks
        [
            QuickPhraseItem(id: "r1_0", phrase: "Have a great day!"),
            QuickPhraseItem(id: "r1_1", phrase: "Hello there!"),
            QuickPhraseItem(id: "r1_2", phrase: "Thank you so much!"),
            QuickPhraseItem(id: "r1_3", phrase: "Sorry for the late reply."),
            QuickPhraseItem(id: "r1_4", phrase: "Great working with you!")
        ],
        // Row 2: On the Way & Timing
        [
            QuickPhraseItem(id: "r2_0", phrase: "Almost there!"),
            QuickPhraseItem(id: "r2_1", phrase: "Just a moment, please."),
            QuickPhraseItem(id: "r2_2", phrase: "I'm on my way."),
            QuickPhraseItem(id: "r2_3", phrase: "Busy now, I'll call you back."),
            QuickPhraseItem(id: "r2_4", phrase: "Call me when you're free.")
        ],
        // Row 3: Work & Confirmation
        [
            QuickPhraseItem(id: "r3_0", phrase: "Let me double-check that."),
            QuickPhraseItem(id: "r3_1", phrase: "Sounds good, let's do it!"),
            QuickPhraseItem(id: "r3_2", phrase: "All done on my end."),
            QuickPhraseItem(id: "r3_3", phrase: "Could you share your location?"),
            QuickPhraseItem(id: "r3_4", phrase: "Made it home safely.")
        ],
        // Row 4: Meetups & Help
        [
            QuickPhraseItem(id: "r4_0", phrase: "Want to grab lunch today?"),
            QuickPhraseItem(id: "r4_1", phrase: "Where are you right now?"),
            QuickPhraseItem(id: "r4_2", phrase: "Let's grab coffee sometime!"),
            QuickPhraseItem(id: "r4_3", phrase: "Could you help me with this?"),
            QuickPhraseItem(id: "r4_4", phrase: "Have a wonderful evening!")
        ]
    ]

    public static let defaultSpanishRows: [[QuickPhraseItem]] = [
        // Row 1: Greetings & Thanks
        [
            QuickPhraseItem(id: "r1_0", phrase: "¡Que tengas un buen día!"),
            QuickPhraseItem(id: "r1_1", phrase: "¡Hola! ¿Cómo estás?"),
            QuickPhraseItem(id: "r1_2", phrase: "¡Muchas gracias!"),
            QuickPhraseItem(id: "r1_3", phrase: "Perdón por responder tarde."),
            QuickPhraseItem(id: "r1_4", phrase: "Un placer trabajar contigo.")
        ],
        // Row 2: On the Way & Timing
        [
            QuickPhraseItem(id: "r2_0", phrase: "¡Ya casi llego!"),
            QuickPhraseItem(id: "r2_1", phrase: "Un momento, por favor."),
            QuickPhraseItem(id: "r2_2", phrase: "Estoy en camino."),
            QuickPhraseItem(id: "r2_3", phrase: "Estoy ocupado, te llamo luego."),
            QuickPhraseItem(id: "r2_4", phrase: "Llámame cuando puedas.")
        ],
        // Row 3: Work & Confirmation
        [
            QuickPhraseItem(id: "r3_0", phrase: "Déjame revisarlo."),
            QuickPhraseItem(id: "r3_1", phrase: "¡Perfecto, hagámoslo!"),
            QuickPhraseItem(id: "r3_2", phrase: "Ya está listo por mi parte."),
            QuickPhraseItem(id: "r3_3", phrase: "¿Me compartes tu ubicación?"),
            QuickPhraseItem(id: "r3_4", phrase: "Ya llegué bien a casa.")
        ],
        // Row 4: Meetups & Help
        [
            QuickPhraseItem(id: "r4_0", phrase: "¿Almorzamos hoy juntos?"),
            QuickPhraseItem(id: "r4_1", phrase: "¿Dónde estás ahora?"),
            QuickPhraseItem(id: "r4_2", phrase: "¿Tomamos un café pronto?"),
            QuickPhraseItem(id: "r4_3", phrase: "¿Me puedes ayudar con esto?"),
            QuickPhraseItem(id: "r4_4", phrase: "¡Que tengas una buena noche!")
        ]
    ]

    public static let defaultPortugueseRows: [[QuickPhraseItem]] = [
        // Row 1: Greetings & Thanks
        [
            QuickPhraseItem(id: "r1_0", phrase: "Tenha um ótimo dia!"),
            QuickPhraseItem(id: "r1_1", phrase: "Olá! Tudo bem?"),
            QuickPhraseItem(id: "r1_2", phrase: "Muito obrigado!"),
            QuickPhraseItem(id: "r1_3", phrase: "Desculpe pela demora."),
            QuickPhraseItem(id: "r1_4", phrase: "Ótimo trabalhar com você!")
        ],
        // Row 2: On the Way & Timing
        [
            QuickPhraseItem(id: "r2_0", phrase: "Estou quase chegando!"),
            QuickPhraseItem(id: "r2_1", phrase: "Só um momento, por favor."),
            QuickPhraseItem(id: "r2_2", phrase: "Estou a caminho."),
            QuickPhraseItem(id: "r2_3", phrase: "Ocupado agora, te ligo depois."),
            QuickPhraseItem(id: "r2_4", phrase: "Me liga quando puder.")
        ],
        // Row 3: Work & Confirmation
        [
            QuickPhraseItem(id: "r3_0", phrase: "Deixa eu conferir isso."),
            QuickPhraseItem(id: "r3_1", phrase: "Combinado, vamos nessa!"),
            QuickPhraseItem(id: "r3_2", phrase: "Tudo pronto por aqui."),
            QuickPhraseItem(id: "r3_3", phrase: "Pode mandar sua localização?"),
            QuickPhraseItem(id: "r3_4", phrase: "Cheguei bem em casa.")
        ],
        // Row 4: Meetups & Help
        [
            QuickPhraseItem(id: "r4_0", phrase: "Vamos almoçar juntos hoje?"),
            QuickPhraseItem(id: "r4_1", phrase: "Onde você está agora?"),
            QuickPhraseItem(id: "r4_2", phrase: "Vamos tomar um café?"),
            QuickPhraseItem(id: "r4_3", phrase: "Pode me ajudar com isso?"),
            QuickPhraseItem(id: "r4_4", phrase: "Tenha uma ótima noite!")
        ]
    ]

    public static let defaultFrenchRows: [[QuickPhraseItem]] = [
        // Row 1: Greetings & Thanks
        [
            QuickPhraseItem(id: "r1_0", phrase: "Passe une excellente journée !"),
            QuickPhraseItem(id: "r1_1", phrase: "Bonjour ! Comment ça va ?"),
            QuickPhraseItem(id: "r1_2", phrase: "Merci beaucoup !"),
            QuickPhraseItem(id: "r1_3", phrase: "Désolé pour la réponse tardive."),
            QuickPhraseItem(id: "r1_4", phrase: "Ravi de travailler avec toi !")
        ],
        // Row 2: On the Way & Timing
        [
            QuickPhraseItem(id: "r2_0", phrase: "J'arrive bientôt !"),
            QuickPhraseItem(id: "r2_1", phrase: "Un instant, s'il te plaît."),
            QuickPhraseItem(id: "r2_2", phrase: "Je suis en route."),
            QuickPhraseItem(id: "r2_3", phrase: "Occupé là, je te rappelle."),
            QuickPhraseItem(id: "r2_4", phrase: "Appelle-moi quand tu es libre.")
        ],
        // Row 3: Work & Confirmation
        [
            QuickPhraseItem(id: "r3_0", phrase: "Laisse-moi vérifier ça."),
            QuickPhraseItem(id: "r3_1", phrase: "Parfait, on fait comme ça !"),
            QuickPhraseItem(id: "r3_2", phrase: "C'est tout bon de mon côté."),
            QuickPhraseItem(id: "r3_3", phrase: "Tu peux envoyer ta position ?"),
            QuickPhraseItem(id: "r3_4", phrase: "Je suis bien rentré.")
        ],
        // Row 4: Meetups & Help
        [
            QuickPhraseItem(id: "r4_0", phrase: "On déjeune ensemble aujourd'hui ?"),
            QuickPhraseItem(id: "r4_1", phrase: "Tu es où en ce moment ?"),
            QuickPhraseItem(id: "r4_2", phrase: "On prend un café bientôt ?"),
            QuickPhraseItem(id: "r4_3", phrase: "Tu peux m'aider avec ça ?"),
            QuickPhraseItem(id: "r4_4", phrase: "Passe une très bonne soirée !")
        ]
    ]

    public static let defaultGermanRows: [[QuickPhraseItem]] = [
        // Row 1: Greetings & Thanks
        [
            QuickPhraseItem(id: "r1_0", phrase: "Ich wünsche dir einen schönen Tag!"),
            QuickPhraseItem(id: "r1_1", phrase: "Hallo! Wie geht es dir?"),
            QuickPhraseItem(id: "r1_2", phrase: "Vielen lieben Dank!"),
            QuickPhraseItem(id: "r1_3", phrase: "Sorry für die späte Antwort."),
            QuickPhraseItem(id: "r1_4", phrase: "Super Zusammenarbeit!")
        ],
        // Row 2: On the Way & Timing
        [
            QuickPhraseItem(id: "r2_0", phrase: "Ich bin gleich da!"),
            QuickPhraseItem(id: "r2_1", phrase: "Einen Moment bitte."),
            QuickPhraseItem(id: "r2_2", phrase: "Ich bin auf dem Weg."),
            QuickPhraseItem(id: "r2_3", phrase: "Gerade beschäftigt, melde mich."),
            QuickPhraseItem(id: "r2_4", phrase: "Ruf mich an, wenn du Zeit hast.")
        ],
        // Row 3: Work & Confirmation
        [
            QuickPhraseItem(id: "r3_0", phrase: "Ich schaue das kurz nach."),
            QuickPhraseItem(id: "r3_1", phrase: "Klingt gut, machen wir so!"),
            QuickPhraseItem(id: "r3_2", phrase: "Von meiner Seite alles fertig."),
            QuickPhraseItem(id: "r3_3", phrase: "Kannst du deinen Standort teilen?"),
            QuickPhraseItem(id: "r3_4", phrase: "Bin gut zu Hause angekommen.")
        ],
        // Row 4: Meetups & Help
        [
            QuickPhraseItem(id: "r4_0", phrase: "Wollen wir heute zusammen essen?"),
            QuickPhraseItem(id: "r4_1", phrase: "Wo bist du gerade?"),
            QuickPhraseItem(id: "r4_2", phrase: "Lust auf einen Kaffee bald?"),
            QuickPhraseItem(id: "r4_3", phrase: "Kannst du mir kurz helfen?"),
            QuickPhraseItem(id: "r4_4", phrase: "Ich wünsche dir einen schönen Abend!")
        ]
    ]

    public static let defaultIndonesianRows: [[QuickPhraseItem]] = [
        // Row 1: Greetings & Thanks
        [
            QuickPhraseItem(id: "r1_0", phrase: "Semoga harimu menyenangkan!"),
            QuickPhraseItem(id: "r1_1", phrase: "Halo! Apa kabar?"),
            QuickPhraseItem(id: "r1_2", phrase: "Terima kasih banyak!"),
            QuickPhraseItem(id: "r1_3", phrase: "Maaf baru balas."),
            QuickPhraseItem(id: "r1_4", phrase: "Senang bekerja sama denganmu!")
        ],
        // Row 2: Commute & Timing
        [
            QuickPhraseItem(id: "r2_0", phrase: "Sebentar lagi sampai!"),
            QuickPhraseItem(id: "r2_1", phrase: "Tunggu sebentar ya."),
            QuickPhraseItem(id: "r2_2", phrase: "Saya sedang di jalan."),
            QuickPhraseItem(id: "r2_3", phrase: "Lagi sibuk, nanti saya hubungi."),
            QuickPhraseItem(id: "r2_4", phrase: "Telepon saya kalau sudah sempat.")
        ],
        // Row 3: Work & Confirmation
        [
            QuickPhraseItem(id: "r3_0", phrase: "Biar saya cek dulu ya."),
            QuickPhraseItem(id: "r3_1", phrase: "Oke, deal!"),
            QuickPhraseItem(id: "r3_2", phrase: "Dari saya sudah beres."),
            QuickPhraseItem(id: "r3_3", phrase: "Boleh kirim lokasinya?"),
            QuickPhraseItem(id: "r3_4", phrase: "Sudah sampai rumah dengan selamat.")
        ],
        // Row 4: Meetups & Help
        [
            QuickPhraseItem(id: "r4_0", phrase: "Makan siang bareng hari ini?"),
            QuickPhraseItem(id: "r4_1", phrase: "Kamu lagi di mana sekarang?"),
            QuickPhraseItem(id: "r4_2", phrase: "Ngopi bareng kapan-kapan?"),
            QuickPhraseItem(id: "r4_3", phrase: "Boleh minta tolong sebentar?"),
            QuickPhraseItem(id: "r4_4", phrase: "Selamat beristirahat malam ini!")
        ]
    ]

    public static let defaultItalianRows: [[QuickPhraseItem]] = [
        // Row 1: Greetings & Thanks
        [
            QuickPhraseItem(id: "r1_0", phrase: "Buona giornata!"),
            QuickPhraseItem(id: "r1_1", phrase: "Ciao! Come stai?"),
            QuickPhraseItem(id: "r1_2", phrase: "Grazie mille!"),
            QuickPhraseItem(id: "r1_3", phrase: "Scusa per il ritardo."),
            QuickPhraseItem(id: "r1_4", phrase: "Piacere di lavorare con te!")
        ],
        // Row 2: Commute & Timing
        [
            QuickPhraseItem(id: "r2_0", phrase: "Arrivo subito!"),
            QuickPhraseItem(id: "r2_1", phrase: "Un attimo, per favore."),
            QuickPhraseItem(id: "r2_2", phrase: "Sono per strada."),
            QuickPhraseItem(id: "r2_3", phrase: "Sono occupato, ti richiamo."),
            QuickPhraseItem(id: "r2_4", phrase: "Chiamami quando sei libero.")
        ],
        // Row 3: Work & Confirmation
        [
            QuickPhraseItem(id: "r3_0", phrase: "Fammi controllare subito."),
            QuickPhraseItem(id: "r3_1", phrase: "Perfetto, facciamo così!"),
            QuickPhraseItem(id: "r3_2", phrase: "Da parte mia è tutto pronto."),
            QuickPhraseItem(id: "r3_3", phrase: "Puoi mandarmi la posizione?"),
            QuickPhraseItem(id: "r3_4", phrase: "Sono tornato a casa bene.")
        ],
        // Row 4: Meetups & Help
        [
            QuickPhraseItem(id: "r4_0", phrase: "Pranziamo insieme oggi?"),
            QuickPhraseItem(id: "r4_1", phrase: "Dove sei adesso?"),
            QuickPhraseItem(id: "r4_2", phrase: "Prendiamo un caffè presto?"),
            QuickPhraseItem(id: "r4_3", phrase: "Puoi darmi una mano?"),
            QuickPhraseItem(id: "r4_4", phrase: "Buona serata!")
        ]
    ]

    public static func defaultRows(for language: QuickPhraseLanguage) -> [[QuickPhraseItem]] {
        switch language {
        case .vietnamese: return defaultRows
        case .english: return defaultEnglishRows
        case .spanish: return defaultSpanishRows
        case .portuguese: return defaultPortugueseRows
        case .french: return defaultFrenchRows
        case .german: return defaultGermanRows
        case .indonesian: return defaultIndonesianRows
        case .italian: return defaultItalianRows
        }
    }

    private func keys(for language: QuickPhraseLanguage) -> (phraseKey: String, tagKey: String) {
        switch language {
        case .vietnamese: return (storageKey, tagStorageKey)
        case .english: return (englishStorageKey, englishTagStorageKey)
        case .spanish: return (spanishStorageKey, spanishTagStorageKey)
        case .portuguese: return (portugueseStorageKey, portugueseTagStorageKey)
        case .french: return (frenchStorageKey, frenchTagStorageKey)
        case .german: return (germanStorageKey, germanTagStorageKey)
        case .indonesian: return (indonesianStorageKey, indonesianTagStorageKey)
        case .italian: return (italianStorageKey, italianTagStorageKey)
        }
    }

    public init(defaults: UserDefaults? = nil) {
        if let defaults {
            self.defaults = defaults
        } else {
            #if os(macOS)
            self.defaults = .standard
            #else
            self.defaults = UserDefaults(suiteName: SharedPreferencesConstants.defaultSuiteName) ?? .standard
            #endif
        }
    }

    public func loadRows(language: QuickPhraseLanguage = .vietnamese) -> [[QuickPhraseItem]] {
        let storage = keys(for: language)
        let customMap: [String: String] = {
            guard let data = defaults.data(forKey: storage.phraseKey),
                  let decoded = try? JSONDecoder().decode([String: String].self, from: data) else {
                return [:]
            }
            return decoded
        }()
        let customTagMap: [String: String] = {
            guard let data = defaults.data(forKey: storage.tagKey),
                  let decoded = try? JSONDecoder().decode([String: String].self, from: data) else {
                return [:]
            }
            return decoded
        }()

        return Self.defaultRows(for: language).map { row in
            row.map { item in
                var copy = item
                if let custom = customMap[item.id], !custom.isEmpty {
                    copy.phrase = custom
                }
                if let rawTag = customTagMap[item.id],
                   let tag = QuickPhraseColorTag(rawValue: rawTag) {
                    copy.colorTag = tag
                }
                return copy
            }
        }
    }

    public func updatePhrase(
        forID id: String,
        newPhrase: String,
        colorTag: QuickPhraseColorTag? = nil,
        language: QuickPhraseLanguage = .vietnamese
    ) {
        let storage = keys(for: language)
        var customMap: [String: String] = [:]
        if let data = defaults.data(forKey: storage.phraseKey),
           let decoded = try? JSONDecoder().decode([String: String].self, from: data) {
            customMap = decoded
        }
        let trimmed = newPhrase.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmed.isEmpty {
            customMap.removeValue(forKey: id)
        } else {
            customMap[id] = trimmed
        }
        if let encoded = try? JSONEncoder().encode(customMap) {
            defaults.set(encoded, forKey: storage.phraseKey)
        }

        if let colorTag {
            var customTagMap: [String: String] = [:]
            if let data = defaults.data(forKey: storage.tagKey),
               let decoded = try? JSONDecoder().decode([String: String].self, from: data) {
                customTagMap = decoded
            }
            customTagMap[id] = colorTag.rawValue
            if let encodedTags = try? JSONEncoder().encode(customTagMap) {
                defaults.set(encodedTags, forKey: storage.tagKey)
            }
        }

        postDidChangeNotification()
    }

    /// Saves a phrase into the first uncustomized slot (scanning bottom row to top row),
    /// returning an existing item if the identical phrase already exists, or replacing the
    /// final slot when all slots have been customized.
    @discardableResult
    public func savePhraseToAvailableSlot(
        _ rawPhrase: String,
        language: QuickPhraseLanguage = .vietnamese,
        maxLength: Int = 48
    ) -> QuickPhraseItem? {
        let clamped = String(rawPhrase.trimmingCharacters(in: .whitespacesAndNewlines).prefix(max(1, maxLength)))
        guard !clamped.isEmpty else { return nil }

        let currentRows = loadRows(language: language)
        for row in currentRows {
            if let existing = row.first(where: { $0.phrase.trimmingCharacters(in: .whitespacesAndNewlines) == clamped }) {
                return existing
            }
        }

        let defaultRows = Self.defaultRows(for: language)
        var targetItem: QuickPhraseItem? = nil
        outerLoop: for rowIdx in stride(from: currentRows.count - 1, through: 0, by: -1) {
            let row = currentRows[rowIdx]
            let defRow = rowIdx < defaultRows.count ? defaultRows[rowIdx] : []
            for itemIdx in stride(from: row.count - 1, through: 0, by: -1) {
                let item = row[itemIdx]
                let defaultPhrase = defRow.first(where: { $0.id == item.id })?.phrase
                if defaultPhrase == item.phrase {
                    targetItem = item
                    break outerLoop
                }
            }
        }

        if targetItem == nil {
            targetItem = currentRows.last?.last
        }
        guard let slot = targetItem else { return nil }
        updatePhrase(forID: slot.id, newPhrase: clamped, language: language)
        return QuickPhraseItem(id: slot.id, phrase: clamped, colorTag: slot.colorTag)
    }

    public func resetToDefaults(language: QuickPhraseLanguage = .vietnamese) {
        let storage = keys(for: language)
        defaults.removeObject(forKey: storage.phraseKey)
        defaults.removeObject(forKey: storage.tagKey)
        postDidChangeNotification()
    }

    private func postDidChangeNotification() {
        NotificationCenter.default.post(name: Self.quickPhrasesDidChangeNotification, object: self)
        #if os(iOS) || os(macOS)
        CFNotificationCenterPostNotification(
            CFNotificationCenterGetDarwinNotifyCenter(),
            CFNotificationName(SharedPreferencesConstants.preferencesDidChangeDarwinNotification as CFString),
            nil,
            nil,
            true
        )
        #endif
    }
}
#endif
